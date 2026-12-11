// libcrystalfrost - newview/llmediadataclient.{h,cpp} (LLMediaDataClient, LLObjectMediaDataClient,
// LLObjectMediaNavigateClient) in C#.
//
// CF-DEVIATION (threading and transport only; the queue logic is Firestorm's):
//  - LLEventTimer's QueueTimer / RetryTimer are deadlines checked by Tick() on the media worker thread (the one thread
//    every method here runs on).
//  - LLCoreHttpUtil::requestPostWithLLSD goes through the media bridge's cap_post op (the library's HTTP stack, its
//    User-Agent and CA bundle); the answer comes back as an "http" event that MediaHttp routes to the handler.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Media
{
    /// <summary>LLMediaDataClientObject: the object a request is about (the C# LLVOVolume media half implements it).</summary>
    public interface IMediaDataClientObject
    {
        byte GetMediaDataCount();
        JsonValue GetMediaDataLLSD(byte index);
        bool IsCurrentMediaUrl(byte index, string url);
        LLUUID GetID();
        void MediaNavigateBounceBack(byte index);
        bool HasMedia();
        void UpdateObjectMediaData(JsonValue mediaDataArray, string versionString);
        double GetMediaInterest();
        string GetCapabilityUrl(string name);
        bool IsDead();
        uint GetMediaVersion();
        bool IsInterestingEnough();
        bool IsNew();
    }

    /// <summary>
    /// The cap_post answers (the bridge's "http" events), routed to the request that asked. Worker thread.
    /// </summary>
    public static class MediaHttp
    {
        public delegate void Callback(bool ok, int status, string message, JsonValue body);

        private static readonly Dictionary<string, Callback> Pending = new Dictionary<string, Callback>();
        private static long _next;

        public static void Post(string url, JsonValue body, Callback done)
        {
            string id = "m" + (++_next);
            Pending[id] = done;
            JsonValue op = JsonValue.Object().Set("op", "cap_post").Set("request_id", id).Set("url", url);
            op.Set("body", body ?? JsonValue.Null());
            MediaNative.Op(op);
        }

        /// <summary>An "http" event from the bridge.</summary>
        public static void OnEvent(JsonValue ev)
        {
            string id = ev["request_id"].AsString();
            if (id == null || !Pending.TryGetValue(id, out Callback done)) return;
            Pending.Remove(id);
            bool ok = ev["ok"].AsBool();
            done(ok, ok ? 200 : ev["status"].AsInt(), ev.Has("message") ? ev["message"].AsString() : "",
                ev.Has("body") ? ev["body"] : JsonValue.Null());
        }

        public static void Clear()
        {
            Pending.Clear();
            PendingMime.Clear();
        }

        // ---- LLViewerMediaImpl::mimeDiscoveryCoro's HTTP HEAD (follow redirects, headers only) ----

        private static readonly Dictionary<string, Action<bool, string>> PendingMime =
            new Dictionary<string, Action<bool, string>>();

        /// <summary>
        /// Asks the library for url's Content-Type (bridge op mime_probe); done(ok, mime_type) runs on the media thread
        /// when the "mime" event comes back. Returns the request id (for Cancel).
        /// </summary>
        public static string ProbeMime(string url, Action<bool, string> done)
        {
            string id = "p" + (++_next);
            PendingMime[id] = done;
            MediaNative.Op(JsonValue.Object().Set("op", "mime_probe").Set("request_id", id).Set("url", url ?? ""));
            return id;
        }

        /// <summary>cancelSuspendedOperation: the answer, when it comes, is dropped.</summary>
        public static void CancelProbe(string requestId)
        {
            if (requestId != null) PendingMime.Remove(requestId);
        }

        /// <summary>A "mime" event from the bridge: {"ev":"mime","request_id","ok","mime_type"}.</summary>
        public static void OnMimeEvent(JsonValue ev)
        {
            string id = ev["request_id"].AsString();
            if (id == null || !PendingMime.TryGetValue(id, out Action<bool, string> done)) return;
            PendingMime.Remove(id);
            done(ev["ok"].AsBool(), ev["mime_type"].AsString() ?? "");
        }
    }

    public abstract class LLMediaDataClient
    {
        public const float QUEUE_TIMER_DELAY = 1.0f;             // seconds
        public const float UNAVAILABLE_RETRY_TIMER_DELAY = 5.0f; // seconds
        public const uint MAX_RETRIES = 4;
        public const uint MAX_SORTED_QUEUE_SIZE = 10000;
        public const uint MAX_ROUND_ROBIN_QUEUE_SIZE = 10000;

        protected const int HTTP_SERVICE_UNAVAILABLE = 503;
        protected const int HTTP_INTERNAL_ERROR = 500;

        // lltextureentry.cpp keys
        public const string OBJECT_ID_KEY = "object_id";
        public const string OBJECT_MEDIA_DATA_KEY = "object_media_data";
        public const string MEDIA_VERSION_KEY = "object_media_version";
        public const string TEXTURE_INDEX_KEY = "texture_index";
        public const string TEXTURE_MEDIA_DATA_KEY = "media_data";

        /// <summary>The clock every timer reads (seconds). Set by the media service; any monotonic source.</summary>
        public static Func<double> Now = () => System.Diagnostics.Stopwatch.GetTimestamp() /
                                               (double)System.Diagnostics.Stopwatch.Frequency;

        /// <summary>gSavedSettings "AudioStreamingMedia" (LLObjectMediaDataClient / NavigateClient::enqueue).</summary>
        public static Func<bool> AudioStreamingMediaEnabled = () => true;

        public enum RequestType
        {
            GET,
            UPDATE,
            NAVIGATE,
            ANY
        }

        public abstract class Request
        {
            private static uint sNum;

            protected readonly IMediaDataClientObject mObject;
            private readonly RequestType mType;
            private readonly uint mNum;
            private uint mRetryCount;
            private double mScore;
            private readonly LLUUID mObjectID;
            private readonly int mFace;
            private LLMediaDataClient mMDC;

            protected Request(RequestType type, IMediaDataClientObject obj, LLMediaDataClient mdc, int face = -1)
            {
                mType = type;
                mObject = obj;
                mNum = ++sNum;
                mMDC = mdc;
                mFace = face;
                mObjectID = obj.GetID();
            }

            public abstract JsonValue GetPayload();
            public abstract Handler CreateHandler();
            public virtual string GetURL() => "";

            public IMediaDataClientObject GetObject() => mObject;
            public uint GetNum() => mNum;
            public uint GetRetryCount() => mRetryCount;
            public void IncRetryCount() => mRetryCount++;
            public RequestType GetRequestType() => mType;
            public double GetScore() => mScore;
            public LLUUID GetID() => mObjectID;
            public int GetFace() => mFace;

            public string GetCapName() => mMDC != null ? mMDC.GetCapabilityName() : "";

            public string GetCapability() => mMDC != null ? GetObject().GetCapabilityUrl(GetCapName()) : "";

            public void ReEnqueue() => mMDC?.Enqueue(this);

            public float GetRetryTimerDelay() => mMDC?.mRetryTimerDelay ?? 0f;

            public uint GetMaxNumRetries() => mMDC?.mMaxNumRetries ?? 0;

            public bool IsObjectValid() => mObject != null && !mObject.IsDead();

            public bool IsNew() => IsObjectValid() && mObject.IsNew();

            public void UpdateScore()
            {
                double tmp = mObject.GetMediaInterest();
                if (tmp != mScore) mScore = tmp;
            }

            public void MarkDead() => mMDC = null;

            public bool IsDead() => mMDC == null || mObject.IsDead();

            public void StartTracking() => mMDC?.TrackRequest(this);

            public void StopTracking() => mMDC?.StopTrackingRequest(this);

            public bool IsMatch(Request other, RequestType matchType = RequestType.ANY) =>
                (matchType == RequestType.ANY || mType == other.mType) && mFace == other.mFace &&
                mObjectID == other.mObjectID;

            public override string ToString() =>
                $"request: num={mNum} type={mType} ID={mObjectID} face={mFace} #retries={mRetryCount}";
        }

        public class Handler
        {
            private readonly Request mRequest;

            public Handler(Request request)
            {
                mRequest = request;
            }

            public Request GetRequest() => mRequest;

            public virtual void OnSuccess(JsonValue content)
            {
                mRequest.StopTracking();
                if (mRequest.IsDead())
                {
                    MediaLog.Warn("MediaDataClient", "dead request " + mRequest);
                }
            }

            public virtual void OnFailure(int status, string message)
            {
                mRequest.StopTracking();
                if (status == HTTP_SERVICE_UNAVAILABLE)
                {
                    float retryTimeout = mRequest.GetRetryTimerDelay();
                    mRequest.IncRetryCount();
                    if (mRequest.GetRetryCount() < mRequest.GetMaxNumRetries())
                    {
                        MediaLog.Info("MediaDataClient", mRequest + " got SERVICE_UNAVAILABLE...retrying in " +
                                                         retryTimeout + " seconds");
                        // Start timer (RetryTimer)
                        mRequest.StartTracking();
                        RetryTimers.Add((Now() + retryTimeout, mRequest));
                    }
                    else
                    {
                        MediaLog.Info("MediaDataClient", mRequest + " got SERVICE_UNAVAILABLE...retry count " +
                                                         mRequest.GetRetryCount() + " exceeds " +
                                                         mRequest.GetMaxNumRetries() + ", not retrying");
                    }
                }
                else
                {
                    MediaLog.Warn("MediaDataClient", mRequest + " http failure " + status + ": " + message);
                }
            }

            /// <summary>The HTTP answer: success when ok (an LLSD map body), else the status.</summary>
            public void Complete(bool ok, int status, string message, JsonValue body)
            {
                if (ok) OnSuccess(body);
                else OnFailure(status, message);
            }
        }

        // ---- RetryTimer (shared by every client: each entry knows its request) ----

        private static readonly List<(double due, Request request)> RetryTimers = new List<(double, Request)>();

        /// <summary>Fires due RetryTimers (RetryTimer::tick). Worker thread, once per media update.</summary>
        public static void TickRetryTimers()
        {
            if (RetryTimers.Count == 0) return;
            double now = Now();
            for (int i = 0; i < RetryTimers.Count;)
            {
                (double due, Request request) = RetryTimers[i];
                if (due > now)
                {
                    i++;
                    continue;
                }
                RetryTimers.RemoveAt(i);
                request.StopTracking();
                if (request.IsDead())
                {
                    MediaLog.Info("MediaDataClient", "RetryTimer fired for dead request: " + request + ", aborting.");
                }
                else
                {
                    MediaLog.Info("MediaDataClient", "RetryTimer fired for: " + request + ", retrying.");
                    request.ReEnqueue();
                }
            }
        }

        public static void ClearRetryTimers() => RetryTimers.Clear();

        // ---- the client ----

        protected readonly LinkedList<Request> mQueue = new LinkedList<Request>();
        protected readonly float mQueueTimerDelay;
        protected readonly float mRetryTimerDelay;
        protected readonly uint mMaxNumRetries;
        protected readonly uint mMaxSortedQueueSize;
        protected readonly uint mMaxRoundRobinQueueSize;
        protected readonly HashSet<Request> mUnQueuedRequests = new HashSet<Request>();

        private bool mQueueTimerIsRunning;
        private double mQueueTimerDue;

        protected LLMediaDataClient(float queueTimerDelay = QUEUE_TIMER_DELAY,
                                    float retryTimerDelay = UNAVAILABLE_RETRY_TIMER_DELAY,
                                    uint maxRetries = MAX_RETRIES,
                                    uint maxSortedQueueSize = MAX_SORTED_QUEUE_SIZE,
                                    uint maxRoundRobinQueueSize = MAX_ROUND_ROBIN_QUEUE_SIZE)
        {
            mQueueTimerDelay = queueTimerDelay;
            mRetryTimerDelay = retryTimerDelay;
            mMaxNumRetries = maxRetries;
            mMaxSortedQueueSize = maxSortedQueueSize;
            mMaxRoundRobinQueueSize = maxRoundRobinQueueSize;
        }

        public float GetRetryTimerDelay() => mRetryTimerDelay;

        public virtual bool IsEmpty() => mQueue.Count == 0;

        public virtual bool IsInQueue(IMediaDataClientObject obj)
        {
            LLUUID id = obj.GetID();
            foreach (Request r in mQueue)
                if (r.GetID() == id) return true;
            foreach (Request r in mUnQueuedRequests)
                if (r.GetID() == id) return true;
            return false;
        }

        public virtual void RemoveFromQueue(IMediaDataClientObject obj)
        {
            LLUUID id = obj.GetID();
            MarkDeadAndRemoveIf(mQueue, r => r.GetID() == id);
            MarkDeadAndRemoveIf(mUnQueuedRequests, r => r.GetID() == id);
        }

        /// <summary>QueueTimer::tick: returns true when the timer should stop.</summary>
        public virtual bool ProcessQueueTimer()
        {
            if (IsDoneProcessing()) return true;
            ServiceQueue();
            ServiceHttp();
            return IsDoneProcessing();
        }

        /// <summary>The QueueTimer: fires every mQueueTimerDelay while running. Worker thread.</summary>
        public void Tick()
        {
            if (!mQueueTimerIsRunning) return;
            double now = Now();
            if (now < mQueueTimerDue) return;
            mQueueTimerDue = now + mQueueTimerDelay;
            if (ProcessQueueTimer())
            {
                // This timer won't fire again.
                mQueueTimerIsRunning = false;
            }
        }

        protected abstract string GetCapabilityName();
        public abstract void Enqueue(Request request);

        protected virtual LinkedList<Request> GetQueue() => mQueue;

        protected virtual bool CanServiceRequest(Request request) => true;

        protected Request Dequeue()
        {
            LinkedList<Request> queue = GetQueue();
            if (queue.Count == 0) return null;
            Request request = queue.First.Value;
            if (CanServiceRequest(request))
            {
                // We will be returning this request, so remove it from the queue.
                queue.RemoveFirst();
                return request;
            }
            // Don't return this request -- it's not ready to be serviced.
            return null;
        }

        protected void PushBack(Request request) => GetQueue().AddFirst(request);

        protected void TrackRequest(Request request) => mUnQueuedRequests.Add(request);

        protected void StopTrackingRequest(Request request) => mUnQueuedRequests.Remove(request);

        protected bool IsDoneProcessing() => IsEmpty() && mUnQueuedRequests.Count == 0;

        protected virtual void ServiceQueue()
        {
            // Peel one off of the items from the queue and execute it
            Request request = Dequeue();
            if (request == null) return;    // Queue is empty.
            if (request.IsDead())
            {
                MediaLog.Info("MediaDataClient", "Skipping dead request " + request);
                return;
            }

            // try to send the HTTP message to the cap url
            string url = request.GetCapability();
            if (!string.IsNullOrEmpty(url))
            {
                JsonValue payload = request.GetPayload();
                // Add this request to the non-queued tracking list
                TrackRequest(request);
                // and make the post
                Handler handler = request.CreateHandler();
                MediaHttp.Post(url, payload, handler.Complete);
            }
            else
            {
                // Cap url doesn't exist.
                if (request.GetRetryCount() < mMaxNumRetries)
                {
                    MediaLog.Warn("MediaDataClient", "Could not send request " + request +
                                                     " (empty cap url), will retry.");
                    // Put this request back at the head of its queue, and retry next time the queue timer fires.
                    request.IncRetryCount();
                    PushBack(request);
                }
                else
                {
                    // This request has exceeded its maximum retry count. It will be dropped.
                    MediaLog.Warn("MediaDataClient", "Could not send request " + request + " for " + mMaxNumRetries +
                                                     " tries, dropping request.");
                }
            }
        }

        // mHttpRequest->update(0): the bridge delivers answers as events
        protected virtual void ServiceHttp()
        {
        }

        protected void StartQueueTimer()
        {
            if (!mQueueTimerIsRunning)
            {
                mQueueTimerIsRunning = true;
                mQueueTimerDue = Now() + mQueueTimerDelay;
            }
        }

        protected void StopQueueTimer() => mQueueTimerIsRunning = false;

        protected static void MarkDeadAndRemoveIf(LinkedList<Request> list, Predicate<Request> match)
        {
            for (LinkedListNode<Request> node = list.First; node != null;)
            {
                LinkedListNode<Request> next = node.Next;
                if (match(node.Value))
                {
                    node.Value.MarkDead();
                    list.Remove(node);
                }
                node = next;
            }
        }

        protected static void MarkDeadAndRemoveIf(HashSet<Request> set, Predicate<Request> match)
        {
            var remove = new List<Request>();
            foreach (Request r in set)
                if (match(r)) remove.Add(r);
            foreach (Request r in remove)
            {
                r.MarkDead();
                set.Remove(r);
            }
        }

        protected static Request Find(IEnumerable<Request> list, Predicate<Request> match)
        {
            foreach (Request r in list)
                if (match(r)) return r;
            return null;
        }
    }

    /// <summary>LLObjectMediaDataClient: the ObjectMedia cap (GET / UPDATE).</summary>
    public sealed class LLObjectMediaDataClient : LLMediaDataClient
    {
        private readonly LinkedList<Request> mRoundRobinQueue = new LinkedList<Request>();
        private bool mCurrentQueueIsTheSortedQueue = true;

        public LLObjectMediaDataClient(float queueTimerDelay = QUEUE_TIMER_DELAY,
                                       float retryTimerDelay = UNAVAILABLE_RETRY_TIMER_DELAY,
                                       uint maxRetries = MAX_RETRIES,
                                       uint maxSortedQueueSize = MAX_SORTED_QUEUE_SIZE,
                                       uint maxRoundRobinQueueSize = MAX_ROUND_ROBIN_QUEUE_SIZE)
            // Firestorm passes only the first three on (the queue sizes keep their defaults)
            : base(queueTimerDelay, retryTimerDelay, maxRetries)
        {
        }

        public void FetchMedia(IMediaDataClientObject obj)
        {
            // Create a get request and put it in the queue.
            Enqueue(new RequestGet(obj, this));
        }

        public void UpdateMedia(IMediaDataClientObject obj)
        {
            // Create an update request and put it in the queue.
            Enqueue(new RequestUpdate(obj, this));
        }

        protected override string GetCapabilityName() => "ObjectMedia";

        protected override LinkedList<Request> GetQueue() =>
            mCurrentQueueIsTheSortedQueue ? mQueue : mRoundRobinQueue;

        private void SortQueue()
        {
            if (mQueue.Count == 0) return;
            // score all elements in the sorted queue.
            foreach (Request r in mQueue) r.UpdateScore();
            // Re-sort the list (std::list::sort is stable; descending score)
            var sorted = new List<Request>(mQueue);
            var keyed = new List<(Request r, int i)>(sorted.Count);
            for (int i = 0; i < sorted.Count; i++) keyed.Add((sorted[i], i));
            keyed.Sort((a, b) =>
            {
                int c = b.r.GetScore().CompareTo(a.r.GetScore());
                return c != 0 ? c : a.i.CompareTo(b.i);
            });
            mQueue.Clear();
            foreach ((Request r, int _) in keyed) mQueue.AddLast(r);

            // ...then cull items over the max
            int size = mQueue.Count;
            if (size > mMaxSortedQueueSize)
            {
                long numToCull = size - mMaxSortedQueueSize;
                MediaLog.Info("MediaDataClient", "sorted queue MAXED OUT! Culling " + numToCull + " items");
                while (numToCull-- > 0)
                {
                    mQueue.Last.Value.MarkDead();
                    mQueue.RemoveLast();
                }
            }
        }

        public override void Enqueue(Request request)
        {
            if (!AudioStreamingMediaEnabled()) return;
            if (request.IsDead())
            {
                MediaLog.Info("MediaDataClient", "not queueing dead request " + request);
                return;
            }

            // Invariants: new requests always go into the sorted queue.
            bool isNew = request.IsNew();
            if (!isNew && request.GetRequestType() == RequestType.GET)
            {
                // For GET requests that are not new, if a matching request is already in the round robin queue,
                // in flight, or being retried, leave it at its current position.
                LLUUID id = request.GetID();
                bool Match(Request r) => r.GetID() == id && r.GetRequestType() == RequestType.GET;
                if (Find(mRoundRobinQueue, Match) != null || Find(mUnQueuedRequests, Match) != null)
                {
                    MediaLog.Info("MediaDataClient", "ALREADY THERE: NOT Queuing request for " + request);
                    return;
                }
            }

            // Remove any existing requests of this type for this object
            {
                LLUUID id = request.GetID();
                RequestType type = request.GetRequestType();
                bool Match(Request r) => r.GetID() == id && (type == RequestType.ANY || r.GetRequestType() == type);
                MarkDeadAndRemoveIf(mQueue, Match);
                MarkDeadAndRemoveIf(mRoundRobinQueue, Match);
                MarkDeadAndRemoveIf(mUnQueuedRequests, Match);
            }

            if (isNew)
            {
                mQueue.AddLast(request);
            }
            else
            {
                if (mRoundRobinQueue.Count > mMaxRoundRobinQueueSize)
                {
                    MediaLog.Info("MediaDataClient", "RR QUEUE MAXED OUT!!!");
                    return;
                }
                // Push the request on the pending queue
                mRoundRobinQueue.AddLast(request);
            }
            // Start the timer if not already running
            StartQueueTimer();
        }

        protected override bool CanServiceRequest(Request request)
        {
            if (mCurrentQueueIsTheSortedQueue)
            {
                if (!request.GetObject().IsInterestingEnough())
                {
                    return false;
                }
            }
            return true;
        }

        private void SwapCurrentQueue()
        {
            // Swap
            mCurrentQueueIsTheSortedQueue = !mCurrentQueueIsTheSortedQueue;
            // If its empty, swap back
            if (GetQueue().Count == 0)
            {
                mCurrentQueueIsTheSortedQueue = !mCurrentQueueIsTheSortedQueue;
            }
        }

        public override bool IsEmpty() => mQueue.Count == 0 && mRoundRobinQueue.Count == 0;

        public override bool IsInQueue(IMediaDataClientObject obj)
        {
            // First, call parent impl.
            if (base.IsInQueue(obj)) return true;
            LLUUID id = obj.GetID();
            return Find(mRoundRobinQueue, r => r.GetID() == id) != null;
        }

        public override void RemoveFromQueue(IMediaDataClientObject obj)
        {
            // First, call parent impl.
            base.RemoveFromQueue(obj);
            LLUUID id = obj.GetID();
            MarkDeadAndRemoveIf(mRoundRobinQueue, r => r.GetID() == id);
        }

        public override bool ProcessQueueTimer()
        {
            if (IsDoneProcessing()) return true;
            SortQueue();
            ServiceQueue();
            ServiceHttp();
            SwapCurrentQueue();
            return IsDoneProcessing();
        }

        public sealed class RequestGet : Request
        {
            public RequestGet(IMediaDataClientObject obj, LLMediaDataClient mdc) : base(RequestType.GET, obj, mdc)
            {
            }

            public override JsonValue GetPayload()
            {
                JsonValue result = JsonValue.Object();
                result.Set("verb", "GET");
                result.Set(OBJECT_ID_KEY, mObject.GetID());
                return result;
            }

            public override Handler CreateHandler() => new GetHandler(this);
        }

        public sealed class RequestUpdate : Request
        {
            public RequestUpdate(IMediaDataClientObject obj, LLMediaDataClient mdc)
                : base(RequestType.UPDATE, obj, mdc)
            {
            }

            public override JsonValue GetPayload()
            {
                JsonValue result = JsonValue.Object();
                result.Set("verb", "UPDATE");
                result.Set(OBJECT_ID_KEY, mObject.GetID());
                JsonValue objectMediaData = JsonValue.Array();
                int end = mObject.GetMediaDataCount();
                for (int i = 0; i < end; ++i)
                {
                    objectMediaData.Add(mObject.GetMediaDataLLSD((byte)i));
                }
                result.Set(OBJECT_MEDIA_DATA_KEY, objectMediaData);
                return result;
            }

            // This just uses the base class's responder.
            public override Handler CreateHandler() => new Handler(this);
        }

        private sealed class GetHandler : Handler
        {
            public GetHandler(Request request) : base(request)
            {
            }

            public override void OnSuccess(JsonValue content)
            {
                base.OnSuccess(content);
                if (GetRequest().IsDead())
                {   // warning emitted from base method.
                    return;
                }
                if (content == null || !content.IsObject)
                {
                    OnFailure(HTTP_INTERNAL_ERROR, "Malformed response contents");
                    return;
                }
                // This responder is only used for GET requests, not UPDATE.
                // Look for an error
                if (content.Has("error"))
                {
                    MediaLog.Warn("MediaDataClient", GetRequest() + " Error getting media data for object: " +
                                                     content["error"]);
                    // XXX Warn user?
                }
                else
                {
                    // Check the data
                    LLUUID objectId = content[OBJECT_ID_KEY].AsUUID();
                    if (objectId != GetRequest().GetObject().GetID())
                    {
                        // NOT good, wrong object id!!
                        MediaLog.Warn("MediaDataClient", GetRequest() + " DROPPING response with wrong object id (" +
                                                         objectId + ")");
                        return;
                    }
                    // Otherwise, update with object media data
                    GetRequest().GetObject().UpdateObjectMediaData(content[OBJECT_MEDIA_DATA_KEY],
                        content.Has(MEDIA_VERSION_KEY) ? content[MEDIA_VERSION_KEY].AsString() : "");
                }
            }
        }
    }

    /// <summary>LLObjectMediaNavigateClient: the ObjectMediaNavigate cap.</summary>
    public sealed class LLObjectMediaNavigateClient : LLMediaDataClient
    {
        public const int ERROR_PERMISSION_DENIED_CODE = 8002;

        public LLObjectMediaNavigateClient(float queueTimerDelay = QUEUE_TIMER_DELAY,
                                           float retryTimerDelay = UNAVAILABLE_RETRY_TIMER_DELAY,
                                           uint maxRetries = MAX_RETRIES,
                                           uint maxSortedQueueSize = MAX_SORTED_QUEUE_SIZE,
                                           uint maxRoundRobinQueueSize = MAX_ROUND_ROBIN_QUEUE_SIZE)
            : base(queueTimerDelay, retryTimerDelay, maxRetries)
        {
        }

        protected override string GetCapabilityName() => "ObjectMediaNavigate";

        public void Navigate(IMediaDataClientObject obj, byte textureIndex, string url)
        {
            Enqueue(new RequestNavigate(obj, this, textureIndex, url));
        }

        public override void Enqueue(Request request)
        {
            if (!AudioStreamingMediaEnabled()) return;
            if (request.IsDead())
            {
                MediaLog.Info("MediaDataClient", "not queuing dead request " + request);
                return;
            }

            // If there's already a matching request in the queue, remove it.
            Request existing = Find(mQueue, r => request.IsMatch(r));
            if (existing != null)
            {
                mQueue.Remove(existing);
            }
            else
            {
                Request unqueued = Find(mUnQueuedRequests, r => request.IsMatch(r));
                if (unqueued != null) mUnQueuedRequests.Remove(unqueued);
            }

            // (Firestorm's "#if 0" isCurrentMediaUrl drop is not compiled)
            mQueue.AddLast(request);
            // Start the timer if not already running
            StartQueueTimer();
        }

        public sealed class RequestNavigate : Request
        {
            private readonly string mURL;

            public RequestNavigate(IMediaDataClientObject obj, LLMediaDataClient mdc, byte textureIndex, string url)
                : base(RequestType.NAVIGATE, obj, mdc, textureIndex)
            {
                mURL = url;
            }

            public override string GetURL() => mURL;

            public override JsonValue GetPayload()
            {
                JsonValue result = JsonValue.Object();
                result.Set(OBJECT_ID_KEY, GetID());
                result.Set(LLMediaEntry.CURRENT_URL_KEY, mURL);
                result.Set(TEXTURE_INDEX_KEY, GetFace());
                return result;
            }

            public override Handler CreateHandler() => new NavigateHandler(this);
        }

        private sealed class NavigateHandler : Handler
        {
            public NavigateHandler(Request request) : base(request)
            {
            }

            public override void OnSuccess(JsonValue content)
            {
                base.OnSuccess(content);
                if (GetRequest().IsDead())
                {   // already warned.
                    return;
                }
                if (content != null && content.Has("error"))
                {
                    JsonValue error = content["error"];
                    int errorCode = error["code"].AsInt();
                    if (errorCode == ERROR_PERMISSION_DENIED_CODE)
                    {
                        MediaLog.Warn("MediaDataClient", GetRequest() + " Navigation denied: bounce back");
                        MediaNavigateBounceBack();
                    }
                    else
                    {
                        MediaLog.Warn("MediaDataClient", GetRequest() + " Error navigating: code=" +
                                                         error["code"] + " message=" + error["message"]);
                    }
                    // XXX Warn user?
                }
                // else: No action required.
            }

            public override void OnFailure(int status, string message)
            {
                base.OnFailure(status, message);
                if (GetRequest().IsDead())
                {   // already warned.
                    return;
                }
                if (status != 503 /* HTTP_SERVICE_UNAVAILABLE */)
                {
                    MediaNavigateBounceBack();
                }
            }

            private void MediaNavigateBounceBack()
            {
                JsonValue payload = GetRequest().GetPayload();
                // bounce the face back
                GetRequest().GetObject().MediaNavigateBounceBack((byte)payload[TEXTURE_INDEX_KEY].AsInt());
            }
        }
    }

    /// <summary>The media code's log (LL_INFOS / LL_WARNS): forwarded to the host by MediaService.</summary>
    public static class MediaLog
    {
        public static Action<string, string> InfoSink;
        public static Action<string, string> WarnSink;

        public static void Info(string tag, string text) => InfoSink?.Invoke(tag, text);
        public static void Warn(string tag, string text) => WarnSink?.Invoke(tag, text);
    }
}

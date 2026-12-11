/*
 * libcrystalfrost - LLSD -> JSON text for events.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include "cf_json.h"

#include <boost/json.hpp>

#include "llbase64.h"

namespace cf
{
    namespace
    {
        boost::json::value convert(const LLSD& val)
        {
            switch (val.type())
            {
            case LLSD::TypeBoolean:
                return boost::json::value(val.asBoolean());
            case LLSD::TypeInteger:
                return boost::json::value(val.asInteger());
            case LLSD::TypeReal:
                return boost::json::value(val.asReal());
            case LLSD::TypeString:
            case LLSD::TypeURI:
            case LLSD::TypeDate:
            case LLSD::TypeUUID:
                return boost::json::value(val.asString());
            case LLSD::TypeBinary:
            {
                const LLSD::Binary& bin = val.asBinary();
                return boost::json::value(LLBase64::encode(bin.data(), bin.size()));
            }
            case LLSD::TypeMap:
            {
                boost::json::object obj;
                for (auto it = val.beginMap(); it != val.endMap(); ++it)
                {
                    obj[it->first] = convert(it->second);
                }
                return obj;
            }
            case LLSD::TypeArray:
            {
                boost::json::array arr;
                for (auto it = val.beginArray(); it != val.endArray(); ++it)
                {
                    arr.push_back(convert(*it));
                }
                return arr;
            }
            case LLSD::TypeUndefined:
            default:
                return nullptr;
            }
        }
    }

    std::string to_json(const LLSD& value)
    {
        return boost::json::serialize(convert(value));
    }
}

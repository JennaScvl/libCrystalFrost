/**
 * libcrystalfrost seam standing in for newview/lldirpicker.h.
 *
 * CF-PORT-NEXT(UPLOAD): the OS folder picker is not ported (see the class).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLDIRPICKER_H
#define LL_LLDIRPICKER_H

#include <boost/signals2.hpp>
#include <string>
#include <vector>

// CF-PORT-NEXT(UPLOAD): the folder picker thread. getFile() picks nothing: the callback never runs, and the
// thread object (which Firestorm deletes when it finishes) deletes itself.
class LLDirPickerThread
{
public:
    typedef boost::signals2::signal<void(const std::vector<std::string>& filenames, std::string dir)> dir_picked_signal_t;

    LLDirPickerThread(const dir_picked_signal_t::slot_type& cb, const std::string &proposed_name) { }
    void getFile() { delete this; }
};


#endif // LL_LLDIRPICKER_H

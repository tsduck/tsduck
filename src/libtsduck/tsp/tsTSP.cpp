//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------

#include "tsTSP.h"
#include "tstspCore.h"


//----------------------------------------------------------------------------
// Constructors and destructors.
//----------------------------------------------------------------------------

ts::TSP::TSP(const std::shared_ptr<tsp::Core>& core, const UString& prefix, PluginType type) :
    Report(core->report().maxSeverity(), prefix, &core->report()),
    _core(core),
    _plugin_type(type)
{
}

ts::TSP::~TSP()
{
}


//----------------------------------------------------------------------------
// Implementation of AbortInterface.
//----------------------------------------------------------------------------

bool ts::TSP::aborting() const
{
    return _tsp_aborting;
}


//----------------------------------------------------------------------------
// Activates or deactivates "joint termination".
//----------------------------------------------------------------------------

bool ts::TSP::useJointTermination(bool on)
{
    if (on && !_use_jt) {
        _use_jt = true;
        const int users = _core->declareJointTerminationUser(true);
        debug(u"using joint termination, now %d plugins use it", users);
    }
    else if (!on && _use_jt) {
        _use_jt = false;
        const int users = _core->declareJointTerminationUser(false);
        debug(u"no longer using joint termination, now %d plugins use it", users);
    }
    return true;
}


//----------------------------------------------------------------------------
// Signaling "joint termination".
//----------------------------------------------------------------------------

void ts::TSP::jointTerminate()
{
    if (_use_jt && !_jt_completed) {
        _jt_completed = true;
        const int remaining = _core->declareJointTermination(totalPacketsInThread());
        debug(u"completed for joint termination, %d plugins remaining", remaining);
    }
}


//----------------------------------------------------------------------------
// Used by the plugin to enter or exit "stalled" state.
//----------------------------------------------------------------------------

bool ts::TSP::startStalled()
{
    // Input plugins cannot be stalled because there is nothing (and nothing to drop) before an input plugin.
    if (_plugin_type == PluginType::INPUT) {
        warning(u"internal error: input plugins cannot be stalled");
        return false;
    }

    // Without --drop-on-stalled-plugin, do nothing, use normal blocking packet processing.
    if (!_core->commonArgs().drop_on_stalled) {
        return false;
    }

    // Already stalled: packets are still dropped.
    // Note: _stalled is only set by the plugin thread itself (here) and cleared by the plugin
    // executor in the same thread, after the plugin returns. So, this test is not racy.
    if (_stalled) {
        return true;
    }

    // Actual state change. The subclass must set _stalled = true, atomically with respect to the
    // packet buffer management (in tsp, under the protection of the global mutex). It must not be
    // set before because other threads may see the plugin as stalled while its slice of buffer
    // is not yet empty.
    debug(u"entering stalled state");
    enterStalledState();

    // Returning true means "drop packets and return asap".
    return _stalled;
}


//----------------------------------------------------------------------------
// Called when the plugin enters "stalled" state.
//----------------------------------------------------------------------------

void ts::TSP::enterStalledState()
{
    // The base implementation only sets the flag. Subclasses may override it but must set the flag.
    _stalled = true;
}

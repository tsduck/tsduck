//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------

#include "tsDispatchArgs.h"


//----------------------------------------------------------------------------
// Check if the global options require an actual dispatch point.
//----------------------------------------------------------------------------

bool ts::DispatchArgs::requiresDispatchPoint() const
{
    return input_mode != DispatchInputMode::SEQUENTIAL || receive_timeout.count() > 0 || hasEvents();
}


//----------------------------------------------------------------------------
// Options of an input of a dispatch point.
//----------------------------------------------------------------------------

ts::DispatchInputArgs::DispatchInputArgs(const UString& shell) :
    Args(u"Input of a tsp dispatch point, end of a branch", u"name [options]", NO_EXIT_ON_ERROR | NO_DEBUG | NO_VERBOSE | NO_VERSION | NO_CONFIG_FILE)
{
    setShell(shell);

    option(u"", 0, STRING, 1, 1);
    help(u"", u"Name of the dispatch point.");

    // Local options.
    option(u"first");
    help(u"first",
         u"Local option. Use this input branch first. "
         u"By default, the first input branch on the command line is used first.");

    option(u"primary");
    help(u"primary",
         u"Local option. This input branch is the primary one. "
         u"When packets are present on the primary input branch, the dispatch point always switches back to it. "
         u"When no packet is received on the primary input branch during the receive timeout, "
         u"the dispatch point switches to another input branch.");

    // Global options.
    option(u"live");
    help(u"live",
         u"Global option. Live input mode: packets from the inactive input branches are dropped. "
         u"By default, the inactive input branches are blocked, without packet loss.");

    option(u"mix");
    help(u"mix",
         u"Global option. Mix input mode: all packets from all input branches are passed as they arrive. "
         u"There is no guarantee on the order of packets between distinct input branches.");

    option<cn::milliseconds>(u"receive-timeout");
    help(u"receive-timeout",
         u"Global option. When no packet is received from the current input branch within the specified timeout, "
         u"switch to the next input branch. With --primary, the default is " +
         UString::Chrono(DispatchArgs::DEFAULT_PRIMARY_TIMEOUT, true) + u". "
         u"Otherwise, there is no timeout by default.");

    option(u"event-command", 0, STRING);
    help(u"event-command", u"'command'",
         u"Global option. When the dispatch point switches to another input, run this external shell command. "
         u"The command receives the following parameters: \"newinput\", the input index before "
         u"the switch, the input index after the switch, the optional user data string from --event-user-data.");

    option(u"event-udp", 0, IPSOCKADDR);
    help(u"event-udp",
         u"Global option. When the dispatch point switches to another input, "
         u"send a short JSON description over UDP/IP to the specified destination.");

    option(u"event-local-address", 0, IPADDR);
    help(u"event-local-address",
         u"Global option. With --event-udp, when the destination is a multicast address, "
         u"specify the IP address of the outgoing local interface.");

    option(u"event-ttl", 0, POSITIVE);
    help(u"event-ttl", u"Global option. With --event-udp, specify the TTL (Time-To-Live) socket option.");

    option(u"event-user-data", 0, STRING);
    help(u"event-user-data", u"'string'",
         u"Global option. A user-defined string which is passed to the --event-command as last "
         u"parameter and to the --event-udp message as \"user-data\" JSON value.");
}

ts::DispatchInputArgs::~DispatchInputArgs()
{
}

bool ts::DispatchInputArgs::getOptions(DispatchInputLocalArgs& local, DispatchArgs& global)
{
    local.first = present(u"first");
    local.primary = present(u"primary");

    const bool has_global = present(u"live") || present(u"mix") || present(u"receive-timeout") || present(u"event-command") ||
        present(u"event-udp") || present(u"event-local-address") || present(u"event-ttl") || present(u"event-user-data");

    if (has_global) {
        if (present(u"live") && present(u"mix")) {
            error(u"--live and --mix are mutually exclusive");
        }
        global.input_mode = present(u"mix") ? DispatchInputMode::MIX : (present(u"live") ? DispatchInputMode::LIVE : DispatchInputMode::SEQUENTIAL);
        getChronoValue(global.receive_timeout, u"receive-timeout");
        getValue(global.event_command, u"event-command");
        getSocketValue(global.event_udp, u"event-udp");
        getIPValue(global.event_local_address, u"event-local-address");
        getIntValue(global.event_ttl, u"event-ttl", 0);
        getValue(global.event_user_data, u"event-user-data");
    }
    return has_global;
}


//----------------------------------------------------------------------------
// Options of an output of a dispatch point.
//----------------------------------------------------------------------------

ts::DispatchOutputArgs::DispatchOutputArgs(const UString& shell) :
    Args(u"Output of a tsp dispatch point, beginning of a branch", u"name [options]", NO_EXIT_ON_ERROR | NO_DEBUG | NO_VERBOSE | NO_VERSION | NO_CONFIG_FILE)
{
    setShell(shell);

    option(u"", 0, STRING, 1, 1);
    help(u"", u"Name of the dispatch point.");

    option(u"lossy");
    help(u"lossy",
         u"Local option. Lossy output: when this output branch is full, the incoming packets are dropped "
         u"for this branch but the input and the other outputs of the dispatch point are not blocked. "
         u"By default, packets are never lost and incoming packets wait until this branch can accept them.");

    option(u"deadly");
    help(u"deadly",
         u"Local option. Deadly output: same as --lossy but, when the first packet is dropped, "
         u"an end of stream is passed to this output branch and no more packet is passed to it. "
         u"By default, packets are never lost and incoming packets wait until this branch can accept them.");
}

ts::DispatchOutputArgs::~DispatchOutputArgs()
{
}

bool ts::DispatchOutputArgs::getOptions(DispatchOutputLocalArgs& local)
{
    if (present(u"lossy") && present(u"deadly")) {
        error(u"--lossy and --deadly are mutually exclusive");
        return false;
    }
    local.mode = present(u"deadly") ? DispatchOutputMode::DEADLY : (present(u"lossy") ? DispatchOutputMode::LOSSY : DispatchOutputMode::SYNC);
    return true;
}

//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------
//!
//!  @file
//!  Transport stream processor: options of dispatch points.
//!
//----------------------------------------------------------------------------

#pragma once
#include "tsArgs.h"
#include "tsIPSocketAddress.h"

namespace ts {
    //!
    //! Input mode of a dispatch point in a transport stream processor graph.
    //! This is a global option of the dispatch point; it characterize how inputs are globally used.
    //! @ingroup plugin
    //!
    enum class DispatchInputMode {
        SEQUENTIAL,  //!< One input branch at a time, other input branches are blocked (default).
        LIVE,        //!< One input branch at a time, packets from other input branches are dropped.
        MIX,         //!< All input branches are mixed, packets are passed as they arrive.
    };

    //!
    //! Output mode of one output of a dispatch point in a transport stream processor graph.
    //! This is a local option of one output of the dispatch point; it applies to that output only.
    //! @ingroup plugin
    //!
    enum class DispatchOutputMode {
        SYNC,    //!< Synchronous output, without packet loss, blocking when necessary (default).
        LOSSY,   //!< Packets are passed when possible, dropped when the output branch is full.
        DEADLY,  //!< As lossy but the output branch is terminated on the first dropped packet.
    };

    //!
    //! Local options of an input of a dispatch point (option -E name).
    //! @ingroup libtsduck plugin
    //!
    class TSDUCKDLL DispatchInputLocalArgs
    {
    public:
        DispatchInputLocalArgs() = default;  //!< Default constructor.
        bool first = false;                  //!< This input is used first.
        bool primary = false;                //!< This input is the primary one.
    };

    //!
    //! Local options of an output of a dispatch point (option -B name).
    //! @ingroup libtsduck plugin
    //!
    class TSDUCKDLL DispatchOutputLocalArgs
    {
    public:
        DispatchOutputLocalArgs() = default;                //!< Default constructor.
        DispatchOutputMode mode = DispatchOutputMode::SYNC; //!< Output mode.
    };

    //!
    //! Global options of a dispatch point.
    //! @ingroup libtsduck plugin
    //!
    class TSDUCKDLL DispatchArgs
    {
    public:
        DispatchArgs() = default;   //!< Default constructor.

        DispatchInputMode input_mode = DispatchInputMode::SEQUENTIAL;  //!< Input mode.
        cn::milliseconds  receive_timeout {};                          //!< Switch to next input after this timeout, zero means none.
        UString           event_command {};                            //!< External shell command to run on input switch.
        IPSocketAddress   event_udp {};                                //!< Remote UDP socket address for event description.
        IPAddress         event_local_address {};                      //!< Outgoing local interface for UDP event description.
        int               event_ttl = 0;                               //!< Time-to-live socket option for event UDP.
        UString           event_user_data {};                          //!< User-defined data string in event messages.

        static constexpr cn::milliseconds DEFAULT_PRIMARY_TIMEOUT = cn::milliseconds(2000);  //!< Default receive timeout with a primary input.

        //!
        //! Check if the global options require an actual dispatch point (cannot be optimized away).
        //! @return True if a dispatch point with one input and one output must still exist.
        //!
        bool requiresDispatchPoint() const;

        //!
        //! Check if event notification is required.
        //! @return True if some event notification is required.
        //!
        bool hasEvents() const { return !event_command.empty() || event_udp.hasPort(); }
    };

    //!
    //! Command line options of an input of a dispatch point: "-E name [options]".
    //! @ingroup libtsduck plugin
    //!
    class TSDUCKDLL DispatchInputArgs: public Args
    {
        TS_NOCOPY(DispatchInputArgs);
    public:
        //!
        //! Constructor.
        //! @param [in] shell Name of the parent command, for help messages.
        //!
        DispatchInputArgs(const UString& shell = UString());

        //!
        //! Virtual destructor.
        //!
        virtual ~DispatchInputArgs() override;

        //!
        //! Get the options after analysis.
        //! @param [out] local Local options of this input.
        //! @param [out] global Global options of the dispatch point.
        //! @return True if at least one global option was specified.
        //!
        bool getOptions(DispatchInputLocalArgs& local, DispatchArgs& global);
    };

    //!
    //! Command line options of an output of a dispatch point: "-B name [options]".
    //! @ingroup libtsduck plugin
    //!
    class TSDUCKDLL DispatchOutputArgs: public Args
    {
        TS_NOCOPY(DispatchOutputArgs);
    public:
        //!
        //! Constructor.
        //! @param [in] shell Name of the parent command, for help messages.
        //!
        DispatchOutputArgs(const UString& shell = UString());

        //!
        //! Virtual destructor.
        //!
        virtual ~DispatchOutputArgs() override;

        //!
        //! Get the options after analysis.
        //! @param [out] local Local options of this output.
        //! @return True on success, false on error.
        //!
        bool getOptions(DispatchOutputLocalArgs& local);
    };
}

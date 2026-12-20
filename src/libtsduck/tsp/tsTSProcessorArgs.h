//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------
//!
//!  @file
//!  Transport stream processor command-line options
//!
//----------------------------------------------------------------------------

#pragma once
#include "tsTSProcessorCommonArgs.h"
#include "tsPluginOptions.h"
#include "tsBranchArgs.h"
#include "tsDuckContext.h"
#include "tsRestArgs.h"
#include "tsArgsWithPlugins.h"
#include "tsTS.h"

namespace ts {
    //!
    //! Transport stream processor options and their command line options.
    //! @ingroup libtsduck plugin
    //!
    class TSDUCKDLL TSProcessorArgs: public TSProcessorCommonArgs
    {
    public:
        size_t                 ts_buffer_size = DEFAULT_BUFFER_SIZE; //!< Size in bytes of the global TS packet buffer.
        size_t                 max_flush_pkt = 0;      //!< Max processed packets before flush.
        size_t                 max_input_pkt = 0;      //!< Max packets per input operation.
        size_t                 max_output_pkt = NPOS;  //!< Max packets per outsput operation. NPOS means unlimited.
        size_t                 init_input_pkt = 0;     //!< Initial number of input packets to read before starting the processing (zero means default).
        size_t                 instuff_nullpkt = 0;    //!< Add input stuffing: add @a instuff_nullpkt null packets every @a instuff_inpkt input packets.
        size_t                 instuff_inpkt = 0;      //!< Add input stuffing: add @a instuff_nullpkt null packets every @a instuff_inpkt input packets.
        size_t                 instuff_start = 0;      //!< Add input stuffing: add @a instuff_start null packets before actual input.
        size_t                 instuff_stop = 0;       //!< Add input stuffing: add @a instuff_end null packets after end of actual input.
        BitRate                fixed_bitrate = 0;      //!< Fixed input bitrate (user-specified).
        cn::milliseconds       bitrate_adj = DEFAULT_BITRATE_INTERVAL; //!< Bitrate adjust interval.
        PacketCounter          init_bitrate_adj = DEFAULT_INIT_BITRATE_PKT_INTERVAL; //!< As long as input bitrate is unknown, reevaluate periodically.
        std::optional<bool>    realtime {};            //!< Use real-time options. If unset, implicit "true" only if any plugin in the chain is declared as real-time.
        cn::milliseconds       receive_timeout {};     //!< Timeout on input operations.
        cn::milliseconds       final_wait = cn::milliseconds(-1);     //!< Time to wait after last input packet. Zero means infinite, negative means none.
        RestArgs               control {u"control port", u"control"}; //!< Options for remote control (TCP/clear or TCP/TLS).
        DuckContext::SavedArgs duck_args {};           //!< Default TSDuck context options for all plugins. Each plugin can override them in its context.
        BranchArgsVector       branches {};            //!< Branches of plugins, in command line order.
        std::map<UString, DispatchArgs> dispatches {}; //!< Global options of dispatch points, indexed by name.

        static constexpr size_t DEFAULT_BUFFER_SIZE = 16 * 1000000;     //!< Default size in bytes of global TS buffer.
        static constexpr size_t MIN_BUFFER_SIZE = 18800;                //!< Minimum size in bytes of global TS buffer.
        static constexpr size_t DEFAULT_MAX_INPUT_PKT_OFFLINE = 0;      //!< Default max packets per input operation in offline mode (unlimited).
        static constexpr size_t DEFAULT_MAX_FLUSH_PKT_OFFLINE = 10000;  //!< Default max packets per flush operation in offline mode.
        static constexpr size_t DEFAULT_MAX_INPUT_PKT_RT = 7;           //!< Default max packets per input operation in offline mode (typical UDP/IP size).
        static constexpr size_t DEFAULT_MAX_FLUSH_PKT_RT = 7;           //!< Default max packets per flush operation in real-time mode (typical UDP/IP size).
        static constexpr PacketCounter DEFAULT_INIT_BITRATE_PKT_INTERVAL = 1000;              //!< Default initial bitrate reevaluation interval, in packets.
        static constexpr cn::milliseconds DEFAULT_BITRATE_INTERVAL = cn::milliseconds(5000);  //!< Default bitrate adjustment interval, in milliseconds.
        static constexpr cn::milliseconds DEFAULT_CONTROL_TIMEOUT = cn::milliseconds(5000);   //!< Default control command reception timeout, in milliseconds.

        //!
        //! Constructor.
        //!
        TSProcessorArgs();

        //!
        //! Add command line option definitions in an Args.
        //! @param [in,out] args Command line arguments to update.
        //!
        void defineArgs(Args& args);

        //!
        //! Load arguments from command line.
        //! Args error indicator is set in case of incorrect arguments.
        //! @param [in,out] duck TSDuck execution context.
        //! @param [in,out] args Command line arguments.
        //! @return True on success, false on error in argument line.
        //!
        bool loadArgs(DuckContext& duck, Args& args);

        //!
        //! Apply default values to options which were not specified on the command line.
        //! @param [in] realtime If true, apply real-time defaults. If false, apply offline defaults.
        //!
        void applyDefaults(bool realtime);

        //!
        //! Define a simple linear chain of plugins, as with TSDuck version 3.
        //! The previous description of branches and dispatch points is erased.
        //! @param [in] input Input plugin.
        //! @param [in] plugins Packet processor plugins.
        //! @param [in] output Output plugin.
        //!
        void setLinearChain(const PluginOptions& input, const PluginOptionsVector& plugins, const PluginOptions& output);

        //!
        //! Add a branch in the description of the graph of plugins.
        //! @param [in] begin Beginning of the branch: input plugin or dispatch output (-B).
        //! @param [in] plugins Packet processor plugins.
        //! @param [in] end End of the branch: output plugin or dispatch input (-E).
        //!
        void addBranch(const BranchEndPointArgs& begin, const PluginOptionsVector& plugins, const BranchEndPointArgs& end);

        //!
        //! Get the total number of plugins in the description of the graph (dispatch points excluded).
        //! @return The total number of plugins.
        //!
        size_t pluginCount() const;

        //!
        //! Format the description of the graph as a command line fragment.
        //! @return The command line equivalent of all branches.
        //!
        UString graphToString() const;

        //!
        //! Format the description of the graph as a Graphviz DOT file.
        //! @param [in,out] out Output stream.
        //!
        void graphToDot(std::ostream& out) const;

        //!
        //! Format the description of the graph as a Graphviz DOT file.
        //! @param [in,out] report Where to report errors.
        //! @param [in] filename Output file name. If @a filename is empty or "-", use the standard output.
        //! @return True on success, false on error (file creation error).
        //!
        bool graphToDot(Report& report, const fs::path& filename) const;

        //!
        //! Format the description of the graph as a draw.io XML file.
        //! @param [in,out] out Output stream.
        //!
        void graphToDrawio(std::ostream& out) const;

        //!
        //! Format the description of the graph as a draw.io XML file.
        //! @param [in,out] report Where to report errors.
        //! @param [in] filename Output file name. If @a filename is empty or "-", use the standard output.
        //! @return True on success, false on error (file creation error).
        //!
        bool graphToDrawio(Report& report, const fs::path& filename) const;

    private:
        // Load the description of the graph from the segments of the command line.
        bool loadGraph(Args& args, const std::vector<ArgsWithPlugins::Segment>& segments, const PluginOptions& default_input, const PluginOptions& default_output);

        // Name of the DOT node for a dispatch point.
        static UString DispatchNodeToDot(const UString& name);
    };
}

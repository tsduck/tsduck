//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------
//!
//!  @file
//!  Transport stream processor: description of a branch of plugins.
//!
//----------------------------------------------------------------------------

#pragma once
#include "tsPluginOptions.h"
#include "tsDispatchArgs.h"

namespace ts {
    //!
    //! Description of one end-point of a branch in a transport stream processor graph.
    //! An "end-point" is either the beginning or the end of a branch.
    //! The beginning of a branch is either an input plugin or an output of a dispatch point (-B).
    //! The end of a branch is either an output plugin or an input of a dispatch point (-E).
    //! @ingroup libtsduck plugin
    //!
    class TSDUCKDLL BranchEndPointArgs
    {
    public:
        //!
        //! Constructor for a plugin end-point.
        //! @param [in] plugin_options Input or output plugin.
        //!
        BranchEndPointArgs(const PluginOptions& plugin_options = PluginOptions()) : plugin(plugin_options) {}

        //!
        //! Build the end-point of a branch which is connected to a dispatch point.
        //! @param [in] name Name of the dispatch point.
        //! @return The branch end-point description.
        //!
        static BranchEndPointArgs Dispatch(const UString& name);

        //!
        //! Build the beginning of a branch which is the output of a dispatch point (-B).
        //! @param [in] name Name of the dispatch point.
        //! @param [in] mode Output mode.
        //! @return The end of branch description.
        //!
        static BranchEndPointArgs DispatchOutput(const UString& name, DispatchOutputMode mode = DispatchOutputMode::SYNC);

        //!
        //! Build the end of a branch which is the input of a dispatch point (-E).
        //! @param [in] name Name of the dispatch point.
        //! @param [in] first This input is used first.
        //! @param [in] primary This input is the primary one.
        //! @return The end of branch description.
        //!
        static BranchEndPointArgs DispatchInput(const UString& name, bool first = false, bool primary = false);

        //!
        //! Check if this end-point of branch is a dispatch point.
        //! @return True if this end-point of branch is a dispatch point, false if this is an input or output plugin.
        //!
        bool isDispatch() const { return !dispatch.empty(); }

        //!
        //! Format the description as a command line fragment.
        //! @param [in] begin True for the beginning of a branch, false for the end.
        //! @return The command line equivalent.
        //!
        UString toString(bool begin) const;

        PluginOptions           plugin {};      //!< Input or output plugin, when @a dispatch is empty.
        UString                 dispatch {};    //!< Name of the dispatch point, empty when an input or output plugin is used.
        DispatchInputLocalArgs  input_args {};  //!< Local options when the branch ends in a dispatch point (-E).
        DispatchOutputLocalArgs output_args {}; //!< Local options when the branch begins at a dispatch point (-B).
    };

    //!
    //! Description of a branch in a transport stream processor graph.
    //! A branch is a linear chain of plugins.
    //! @ingroup libtsduck plugin
    //!
    class TSDUCKDLL BranchArgs
    {
    public:
        //!
        //! Default constructor.
        //!
        BranchArgs() = default;

        //!
        //! Constructor.
        //! @param [in] branch_begin Beginning of the branch.
        //! @param [in] branch_plugins Packet processor plugins.
        //! @param [in] branch_end End of the branch.
        //!
        BranchArgs(const BranchEndPointArgs& branch_begin, const PluginOptionsVector& branch_plugins, const BranchEndPointArgs& branch_end);

        //!
        //! Format the description as a command line fragment.
        //! @return The command line equivalent.
        //!
        UString toString() const;

        BranchEndPointArgs  begin {};    //!< Beginning of the branch: input plugin or dispatch output (-B).
        PluginOptionsVector plugins {};  //!< Packet processor plugins.
        BranchEndPointArgs  end {};      //!< End of the branch: output plugin or dispatch input (-E).
    };

    //!
    //! A vector of transport stream processor branches.
    //!
    using BranchArgsVector = std::vector<BranchArgs>;
}

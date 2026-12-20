//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------
//!
//!  @file
//!  Transport stream processor: Build and validate a graph of plugins.
//!
//----------------------------------------------------------------------------

#pragma once
#include "tsTSProcessorArgs.h"
#include "tsReport.h"

namespace ts::tsp {
    //!
    //! Build and validate the model of a graph of plugins from the TS processor options.
    //! @ingroup libtsduck plugin
    //!
    //! The builder checks the consistency of the graph (dispatch points, no loop, no partitioning),
    //! removes the dispatch points with one input and one output which do not need to exist,
    //! assigns global plugin numbers and computes a topological order of branches.
    //!
    class GraphBuilder
    {
        TS_NOBUILD_NOCOPY(GraphBuilder);
    public:
        //!
        //! Reference to one plugin in the model.
        //!
        class PluginModel
        {
        public:
            PluginType    type = PluginType::PROCESSOR;  //!< Plugin type.
            PluginOptions options {};                    //!< Plugin name and options.
            size_t        index = 0;                     //!< Global plugin index, in command line order.
        };

        //!
        //! Model of one branch.
        //!
        class BranchModel
        {
        public:
            BranchEndPointArgs            begin {};    //!< Beginning of the branch (only dispatch information is used).
            BranchEndPointArgs            end {};      //!< End of the branch (only dispatch information is used).
            std::vector<PluginModel> plugins {};  //!< All plugins in the branch, including input and output plugins.
        };

        //!
        //! Constructor.
        //! @param [in] args TS processor options.
        //! @param [in,out] report Where to report errors.
        //!
        GraphBuilder(const TSProcessorArgs& args, Report& report);

        //!
        //! Build and validate the model of the graph.
        //! @return True on success, false on error.
        //!
        bool build();

        //!
        //! Get the branches of the graph, after optimization, in command line order.
        //! @return A constant reference to the vector of branches.
        //!
        const std::vector<BranchModel>& branches() const { return _branches; }

        //!
        //! Get a topological order of the branches: a branch always comes after the branches which feed it.
        //! @return A constant reference to a vector of branch indexes.
        //!
        const std::vector<size_t>& topologicalOrder() const { return _topo_order; }

        //!
        //! Get the global options of the remaining dispatch points.
        //! @return A constant reference to the map of dispatch points options.
        //!
        const std::map<UString, DispatchArgs>& dispatches() const { return _dispatches; }

        //!
        //! Get the total number of plugins.
        //! @return The total number of plugins.
        //!
        size_t pluginCount() const { return _plugin_count; }

    private:
        const TSProcessorArgs&          _args;
        Report&                         _report;
        size_t                          _plugin_count = 0;
        std::vector<BranchModel>        _branches {};
        std::vector<size_t>             _topo_order {};
        std::map<UString, DispatchArgs> _dispatches {};

        // Lists of branches ending in (inputs) and beginning at (outputs) each dispatch point.
        void collectPorts(std::map<UString, std::vector<size_t>>& inputs, std::map<UString, std::vector<size_t>>& outputs) const;

        // Check the absence of loop and compute the topological order.
        bool checkLoops();

        // Check the absence of partitioning.
        bool checkPartitioning();

        // Remove dispatch points with one input and one output when possible.
        void optimize();
    };
}

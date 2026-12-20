//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------
//!
//!  @file
//!  Transport stream processor: Graph of plugins.
//!
//----------------------------------------------------------------------------

#pragma once
#include "tstspBranch.h"
#include "tstspPluginExecutor.h"
#include "tstspDispatchPoint.h"
#include "tsPluginEventHandlerRegistry.h"
#include "tsTSProcessorArgs.h"

namespace ts::tsp {
    //!
    //! Graph of plugins in a transport stream processor.
    //! @ingroup libtsduck plugin
    //!
    //! The graph owns all branches, plugin executors and dispatch points.
    //!
    class Graph
    {
        TS_NOBUILD_NOCOPY(Graph);
    public:
        //!
        //! Constructor.
        //! @param [in] core Shared pointer to the transport stream processor internal core API.
        //! @param [in,out] args TS processor options. Must remain valid during the life of the graph.
        //! Some default values are adjusted.
        //! @param [in] handlers Registry of event handlers.
        //!
        Graph(const std::shared_ptr<Core>& core, TSProcessorArgs& args, const PluginEventHandlerRegistry& handlers);

        //!
        //! Destructor.
        //! Abort and wait for the termination of all threads.
        //!
        ~Graph();

        //!
        //! Build the graph: validate, load plugins and analyze their options.
        //! @return True on success, false on error.
        //!
        bool build();

        //!
        //! Start the graph: start all plugins, preload input buffers, start all threads.
        //! @return True on success, false on error.
        //!
        bool start();

        //!
        //! Abort all plugins and dispatch points. Can be invoked from any thread.
        //!
        void abort();

        //!
        //! Wait for the termination of all threads.
        //!
        void waitForTermination();

        //!
        //! Get all plugin executors, indexed by global plugin index.
        //! @return A constant reference to the vector of plugin executors.
        //!
        const std::vector<PluginExecutor*>& plugins() const { return _plugins; }

        //!
        //! Get all dispatch points.
        //! @return A constant reference to the vector of dispatch points.
        //!
        const std::vector<DispatchPoint*>& dispatches() const { return _dispatches; }

        //!
        //! Find a dispatch point by name.
        //! @param [in] name Name of the dispatch point.
        //! @return The dispatch point or a null pointer if not found.
        //!
        DispatchPoint* findDispatch(const UString& name) const;

        //!
        //! Get all branches.
        //! @return A constant reference to the vector of branches.
        //!
        const std::vector<Branch*>& branches() const { return _branches; }

    private:
        std::shared_ptr<Core>             _core;
        TSProcessorArgs&                  _args;
        const PluginEventHandlerRegistry& _handlers;
        std::vector<Branch*>              _branches {};    // Indexed by branch index.
        std::vector<size_t>               _topo_order {};  // Topological order of branches.
        std::vector<PluginExecutor*>      _plugins {};     // Indexed by global plugin index.
        std::vector<DispatchPoint*>       _dispatches {};
        bool                              _started = false;

        // Deallocate everything.
        void cleanup();

        // Get the branch which feeds the first input of a dispatch point.
        Branch* firstInputBranch(DispatchPoint* dp) const;
    };
}

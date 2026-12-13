//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------

#include "tsPluginRepository.h"
#include "tsTSProcessorCommonArgs.h"
#include "tstspCore.h"
#include "tsApplicationSharedLibrary.h"
#include "tsEnvironment.h"
#include "tsAlgorithm.h"
#include "tsCerrReport.h"

TS_DEFINE_SINGLETON(ts::PluginRepository);
ts::PluginRepository::PluginRepository() {}


//----------------------------------------------------------------------------
// Options for --list-processor.
//----------------------------------------------------------------------------

const ts::Names& ts::PluginRepository::ListProcessorEnum()
{
    // Thread-safe init-safe static data patterns.
    static const Names data {
        {u"all",          LIST_ALL},
        {u"input",        LIST_INPUT  | LIST_COMPACT},
        {u"output",       LIST_OUTPUT | LIST_COMPACT},
        {u"packet",       LIST_PACKET | LIST_COMPACT},
        {u"names-input",  LIST_INPUT  | LIST_NAMES},
        {u"names-output", LIST_OUTPUT | LIST_NAMES},
        {u"names-packet", LIST_PACKET | LIST_NAMES},
    };
    return data;
}


//----------------------------------------------------------------------------
// Plugin registration.
//----------------------------------------------------------------------------

void ts::PluginRepository::registerInput(const UString& name, InputPluginFactory allocator)
{
    CERR.debug(u"registering input plugin \"%s\", status: %s", name, allocator != nullptr ? u"ok" : u"error, no allocator");
    if (allocator != nullptr) {
        if (_input_plugins[name] == nullptr) {
            _input_plugins[name] = allocator;
        }
        else {
            CERR.debug(u"duplicated input plugin \"%s\" ignored", name);
        }
    }
}

void ts::PluginRepository::registerProcessor(const UString& name, ProcessorPluginFactory allocator)
{
    CERR.debug(u"registering processor plugin \"%s\", status: %s", name, allocator != nullptr ? u"ok" : u"error, no allocator");
    if (allocator != nullptr) {
        if (_processor_plugins[name] == nullptr) {
            _processor_plugins[name] = allocator;
        }
        else {
            CERR.debug(u"duplicated packet processor plugin \"%s\" ignored", name);
        }
    }
}

void ts::PluginRepository::registerOutput(const UString& name, OutputPluginFactory allocator)
{
    CERR.debug(u"registering output plugin \"%s\", status: %s", name, allocator != nullptr ? u"ok" : u"error, no allocator");
    if (allocator != nullptr) {
        if (_output_plugins[name] == nullptr) {
            _output_plugins[name] = allocator;
        }
        else {
            CERR.debug(u"duplicated output plugin \"%s\" ignored", name);
        }
    }
}

ts::PluginRepository::Register::Register(const UString& name, InputPluginFactory allocator)
{
    PluginRepository::Instance().registerInput(name, allocator);
}

ts::PluginRepository::Register::Register(const UString& name, ProcessorPluginFactory allocator)
{
    PluginRepository::Instance().registerProcessor(name, allocator);
}

ts::PluginRepository::Register::Register(const UString& name, OutputPluginFactory allocator)
{
    PluginRepository::Instance().registerOutput(name, allocator);
}


//----------------------------------------------------------------------------
// Get plugins by name.
//----------------------------------------------------------------------------

template<typename FACTORY>
FACTORY ts::PluginRepository::getFactory(const UString& plugin_name, const UString& plugin_type, const std::map<UString,FACTORY>& plugin_map, Report& report)
{
    // Search plugin in current cache.
    auto it = plugin_map.find(plugin_name);

    // Load a shared library if not found and allowed.
    if (it == plugin_map.end() && _shared_library_allowed) {
        // Load shareable library. Use name resolution. Use permanent mapping to keep
        // the shareable image in memory after returning from this function. Also make
        // sure to include the plugin's directory in the shared library search path:
        // an extension may install a library in the same directory as the plugin.
        ApplicationSharedLibrary shlib(plugin_name, u"tsplugin_", PLUGINS_PATH_ENVIRONMENT_VARIABLE, SharedLibraryFlags::PERMANENT, report);
        if (shlib.isLoaded()) {
            // Search again if the shareable library was loaded.
            // The shareable library is supposed to register its plugins on initialization.
            it = plugin_map.find(plugin_name);
        }
        else {
            report.error(shlib.errorMessage());
            // If a shared library was loaded but registered its plugin with the wrong name,
            // then plugin_map was modified but the previous 'plugin_map.end()' in invalidated.
            // So, just to make sure  we don't fail on invalid plugins, reassign it.
            it = plugin_map.end();
        }
    }

    // Return the factory function if one was found.
    if (it != plugin_map.end()) {
        assert(it->second != nullptr);
        return it->second;
    }
    else {
        report.error(u"%s plugin %s not found", plugin_type, plugin_name);
        return nullptr;
    }
}

ts::PluginRepository::InputPluginFactory ts::PluginRepository::getInput(const UString& name, Report& report)
{
    return getFactory(name, u"input", _input_plugins, report);
}

ts::PluginRepository::ProcessorPluginFactory ts::PluginRepository::getProcessor(const UString& name, Report& report)
{
    return getFactory(name, u"processor", _processor_plugins, report);
}

ts::PluginRepository::OutputPluginFactory ts::PluginRepository::getOutput(const UString& name, Report& report)
{
    return getFactory(name, u"output", _output_plugins, report);
}


//----------------------------------------------------------------------------
// Get the names of all registered plugins.
//----------------------------------------------------------------------------

ts::UStringList ts::PluginRepository::inputNames() const
{
    return MapKeysList(_input_plugins);
}

ts::UStringList ts::PluginRepository::processorNames() const
{
    return MapKeysList(_processor_plugins);
}

ts::UStringList ts::PluginRepository::outputNames() const
{
    return MapKeysList(_output_plugins);
}


//----------------------------------------------------------------------------
// A minimal implementation of TSP which only acts as a Report.
//----------------------------------------------------------------------------

namespace {
    class ReportTSP: public ts::TSP
    {
        TS_NOBUILD_NOCOPY(ReportTSP);
    public:
        ReportTSP(const ts::TSProcessorCommonArgs& args, ts::PluginType type, Report& report) : ts::TSP(std::make_shared<ts::tsp::Core>(args, report), ts::UString(), type) {}
        virtual ts::UString pluginName() const override { return ts::UString(); }
        virtual ts::Plugin* plugin() const override { return nullptr; }
        virtual size_t pluginIndex() const override { return 0; }
        virtual size_t pluginCount() const override { return 0; }
        virtual void signalPluginEvent(uint32_t, ts::Object*) const override {}
    };
}


//----------------------------------------------------------------------------
// Load all available tsp processors.
//----------------------------------------------------------------------------

void ts::PluginRepository::loadAllPlugins(Report& report)
{
    // Do nothing if loading dynamic libraries is disallowed.
    if (!_shared_library_allowed) {
        return;
    }

    // Get list of shared library files
    UStringVector files;
    ApplicationSharedLibrary::GetPluginList(files, u"tsplugin_", PLUGINS_PATH_ENVIRONMENT_VARIABLE);

    // Load all plugins, let them register their plugins.
    for (size_t i = 0; i < files.size(); ++i) {
        // Permanent load.
        SharedLibrary shlib(files[i], SharedLibraryFlags::PERMANENT, report);
        CERR.debug(u"loaded plugin file \"%s\", status: %s", files[i], shlib.isLoaded());
    }
}


//----------------------------------------------------------------------------
// List all tsp processors.
//----------------------------------------------------------------------------

ts::UString ts::PluginRepository::listPlugins(bool loadAll, Report& report, int flags)
{
    // Output text, use some preservation.
    UString out;
    out.reserve(5000);

    // Load all shareable plugins first.
    if (loadAll) {
        loadAllPlugins(report);
    }

    // Compute max name width of all plugins.
    size_t name_width = 0;
    if ((flags & (LIST_COMPACT | LIST_NAMES)) == 0) {
        if ((flags & LIST_INPUT) != 0) {
            for (const auto& it : _input_plugins) {
                name_width = std::max(name_width, it.first.width());
            }
        }
        if ((flags & LIST_PACKET) != 0) {
            for (const auto& it : _processor_plugins) {
                name_width = std::max(name_width, it.first.width());
            }
        }
        if ((flags & LIST_OUTPUT) != 0) {
            for (const auto& it : _output_plugins) {
                name_width = std::max(name_width, it.first.width());
            }
        }
    }

    // List capabilities: activate each plugin using a minimal implementation of TSP.
    TSProcessorCommonArgs tsp_args;
    ReportTSP input_tsp(tsp_args, PluginType::INPUT, report);
    if ((flags & LIST_INPUT) != 0) {
        if ((flags & (LIST_COMPACT | LIST_NAMES)) == 0) {
            out += u"\nList of tsp input plugins:\n\n";
        }
        for (const auto& it : _input_plugins) {
            Plugin* p = it.second(&input_tsp);
            ListOnePlugin(out, it.first, p, name_width, flags);
            delete p;
        }
    }

    ReportTSP output_tsp(tsp_args, PluginType::OUTPUT, report);
    if ((flags & LIST_OUTPUT) != 0) {
        if ((flags & (LIST_COMPACT | LIST_NAMES)) == 0) {
            out += u"\nList of tsp output plugins:\n\n";
        }
        for (const auto& it : _output_plugins) {
            Plugin* p = it.second(&output_tsp);
            ListOnePlugin(out, it.first, p, name_width, flags);
            delete p;
        }
    }

    ReportTSP proc_tsp(tsp_args, PluginType::PROCESSOR, report);
    if ((flags & LIST_PACKET) != 0) {
        if ((flags & (LIST_COMPACT | LIST_NAMES)) == 0) {
            out += u"\nList of tsp packet processor plugins:\n\n";
        }
        for (const auto& it : _processor_plugins) {
            Plugin* p = it.second(&proc_tsp);
            ListOnePlugin(out, it.first, p, name_width, flags);
            delete p;
        }
    }

    return out;
}


//----------------------------------------------------------------------------
// List one plugin.
//----------------------------------------------------------------------------

void ts::PluginRepository::ListOnePlugin(UString& out, const UString& name, Plugin* plugin, size_t name_width, int flags)
{
    if ((flags & LIST_NAMES) != 0) {
        out += name;
        out += u"\n";
    }
    else if ((flags & LIST_COMPACT) != 0) {
        out += name;
        out += u":";
        out += plugin->getDescription();
        out += u"\n";
    }
    else {
        out += u"  ";
        out += name.toJustifiedLeft(name_width + 1, u'.', false, 1);
        out += u" ";
        out += plugin->getDescription();
        out += u"\n";
    }
}

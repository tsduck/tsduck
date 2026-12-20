//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------

#include "tsArgsWithPlugins.h"
#include "tsPluginRepository.h"
#include "tsDuckConfigFile.h"
#include "tsSysUtils.h"
#include "tsOutputPager.h"


//----------------------------------------------------------------------------
// Constructors
//----------------------------------------------------------------------------

ts::ArgsWithPlugins::ArgsWithPlugins(size_t min_inputs,
                                     size_t max_inputs,
                                     size_t min_plugins,
                                     size_t max_plugins,
                                     size_t min_outputs,
                                     size_t max_outputs,
                                     const ts::UString& description,
                                     const ts::UString& syntax,
                                     int flags) :
    Args(description, UString(), flags),
    _min_inputs(min_inputs),
    _max_inputs(max_inputs),
    _min_plugins(min_plugins),
    _max_plugins(max_plugins),
    _min_outputs(min_outputs),
    _max_outputs(max_outputs)
{
    setDirectSyntax(syntax);

    option(u"list-plugins", 'l', PluginRepository::ListProcessorEnum(), 0, 1, true);
    help(u"list-plugins", u"List all available plugins.");
}


//----------------------------------------------------------------------------
// Get a formatted help text.
//----------------------------------------------------------------------------

ts::UString ts::ArgsWithPlugins::getHelpText(HelpFormat format, size_t line_width) const
{
    // Call superclass.
    UString text(Args::getHelpText(format, line_width));

    // Add specific options.
    if (format == HELP_OPTIONS) {
        if (_max_inputs > 0) {
            if (!text.empty()) {
                text += LINE_FEED;
            }
            text.append(u"-I:string");
        }
        if (_max_plugins > 0) {
            if (!text.empty()) {
                text += LINE_FEED;
            }
            text.append(u"-P:string");
        }
        if (_max_outputs > 0) {
            if (!text.empty()) {
                text += LINE_FEED;
            }
            text.append(u"-O:string");
        }
        if (_allow_dispatch) {
            if (!text.empty()) {
                text += LINE_FEED;
            }
            text.append(u"-B:string");
            text += LINE_FEED;
            text.append(u"-E:string");
        }
    }
    return text;
}


//----------------------------------------------------------------------------
// Set the syntax.
//----------------------------------------------------------------------------

// Virtual version.
void ts::ArgsWithPlugins::setSyntax(const UString& syntax)
{
    setDirectSyntax(syntax);
}

// Non-virtual version.
void ts::ArgsWithPlugins::setDirectSyntax(const UString& syntax)
{
    // Add plugin definitions.
    _base_syntax = syntax;
    UString s(syntax);
    if (_max_inputs > 0) {
        s.append(u" \\\n    [-I input-name [input-options]]");
        if (_max_inputs > 1) {
            s.append(u" ...");
        }
    }
    if (_max_plugins > 0) {
        s.append(u" \\\n    [-P processor-name [processor-options]]");
        if (_max_plugins > 1) {
            s.append(u" ...");
        }
    }
    if (_max_outputs > 0) {
        s.append(u" \\\n    [-O output-name [output-options]]");
        if (_max_outputs > 1) {
            s.append(u" ...");
        }
    }
    if (_allow_dispatch) {
        s.append(u" \\\n    [-B dispatch-name [dispatch-output-options]] ...");
        s.append(u" \\\n    [-E dispatch-name [dispatch-input-options]] ...");
    }

    // Call superclass.
    Args::setSyntax(s);
}


//----------------------------------------------------------------------------
// Allow the options -B and -E.

void ts::ArgsWithPlugins::allowDispatchPoints(bool on)
{
    _allow_dispatch = on;
    setDirectSyntax(_base_syntax);
}


// Check if the command line contains dispatch points.

bool ts::ArgsWithPlugins::hasDispatchPoints() const
{
    return std::any_of(_segments.begin(), _segments.end(), [](const Segment& seg) {
        return seg.type == SegmentType::DISPATCH_INPUT || seg.type == SegmentType::DISPATCH_OUTPUT;
    });
}


// Get plugins of a given type, after command line analysis.
//----------------------------------------------------------------------------

size_t ts::ArgsWithPlugins::pluginCount(PluginType type) const
{
    const auto it = _plugins.find(type);
    return it == _plugins.end() ? 0 : it->second.size();
}

void ts::ArgsWithPlugins::getPlugins(PluginOptionsVector& plugins, PluginType type) const
{
    const auto it = _plugins.find(type);
    if (it == _plugins.end()) {
        plugins.clear();
    }
    else {
        plugins = it->second;
    }
}

void ts::ArgsWithPlugins::getPlugin(PluginOptions& plugin, PluginType type, const UChar* def_value, size_t index) const
{
    const auto it = _plugins.find(type);
    if (it == _plugins.end() || index >= it->second.size()) {
        // Index is not valid.
        plugin.name = def_value;
        plugin.args.clear();
    }
    else {
        plugin = it->second[index];
    }
}


//----------------------------------------------------------------------------
// Analyze the command line.
//----------------------------------------------------------------------------

bool ts::ArgsWithPlugins::analyze(const UString& command, bool processRedirections)
{
    // Call superclass which, in turn, calls our virtual analyze(UString, UStringVector, bool).
    return Args::analyze(command, processRedirections);
}

bool ts::ArgsWithPlugins::analyze(int argc, char* argv[], bool processRedirections)
{
    // Call superclass which, in turn, calls our virtual analyze(UString, UStringVector, bool).
    return Args::analyze(argc, argv, processRedirections);
}

bool ts::ArgsWithPlugins::analyze(const UString& app_name, const UStringVector& arguments, bool processRedirections)
{
    // Clear plugins.
    _plugins.clear();
    _segments.clear();

    // Process redirections.
    ts::UStringVector args(arguments);
    if (processRedirections && !processArgsRedirection(args)) {
        return false;
    }

    // Locate the first processor option. All preceeding options are command-specific options and must be analyzed.
    SegmentType plugin_type = SegmentType::PROCESSOR;
    size_t plugin_index = nextProcOpt(args, 0, plugin_type);

    // Analyze the command-specifc options, not including the plugin options, not processing redirections.
    if (!Args::analyze(app_name, UStringVector(args.begin(), args.begin() + plugin_index), false)) {
        return false;
    }

    // Process the --list-plugins options.
    if (present(u"list-plugins")) {
        processListPlugins();
        invalidate();
        return false;
    }

    // Locate all plugins.
    while (plugin_index < args.size()) {

        // Check that a plugin name is present after the processor option.
        if (plugin_index + 1 >= args.size()) {
            error(u"missing plugin name for option %s", args[plugin_index]);
            break;
        }

        // Record plugin name and parameters.
        Segment seg;
        seg.type = plugin_type;
        seg.options.name = args[plugin_index + 1];

        // Search for next plugin.
        const size_t start = plugin_index;
        plugin_index = nextProcOpt(args, plugin_index + 2, plugin_type);

        // Now set options of previous plugin.
        seg.options.args.insert(seg.options.args.begin(), args.begin() + start + 2, args.begin() + plugin_index);
        _segments.push_back(seg);

        // Also store plugins by type.
        switch (seg.type) {
            case SegmentType::INPUT: _plugins[PluginType::INPUT].push_back(seg.options); break;
            case SegmentType::PROCESSOR: _plugins[PluginType::PROCESSOR].push_back(seg.options); break;
            case SegmentType::OUTPUT: _plugins[PluginType::OUTPUT].push_back(seg.options); break;
            case SegmentType::DISPATCH_OUTPUT:
            case SegmentType::DISPATCH_INPUT:
            default: break;
        }
    }

    // Load default plugins.
    loadDefaultPlugins(PluginType::INPUT, u"default.input");
    loadDefaultPlugins(PluginType::PROCESSOR, u"default.plugin");
    loadDefaultPlugins(PluginType::OUTPUT, u"default.output");

    const size_t in_count = pluginCount(PluginType::INPUT);
    const size_t proc_count = pluginCount(PluginType::PROCESSOR);
    const size_t out_count = pluginCount(PluginType::OUTPUT);

    // Check min and max number of occurrences of each plugin type.
    if (in_count < _min_inputs) {
        error(u"not enough input plugins, need at least %d", _min_inputs);
        return false;
    }
    if (out_count < _min_outputs) {
        error(u"not enough output plugins, need at least %d", _min_outputs);
        return false;
    }
    if (proc_count < _min_plugins) {
        error(u"not enough packet processor plugins, need at least %d", _min_plugins);
        return false;
    }
    if (in_count > _max_inputs) {
        error(u"too many input plugins, need at most %d", _max_inputs);
        return false;
    }
    if (out_count > _max_outputs) {
        error(u"too many output plugins, need at most %d", _max_outputs);
        return false;
    }
    if (proc_count > _max_plugins) {
        error(u"too many packet processor plugins, need at most %d", _max_plugins);
        return false;
    }

    return true;
}


//----------------------------------------------------------------------------
// Search the next plugin option.
//----------------------------------------------------------------------------

size_t ts::ArgsWithPlugins::nextProcOpt(const UStringVector& args, size_t index, SegmentType& type)
{
    while (index < args.size()) {
        const UString& arg(args[index]);
        if (arg == u"-I") {
            type = SegmentType::INPUT;
            return index;
        }
        if (arg == u"-O") {
            type = SegmentType::OUTPUT;
            return index;
        }
        if (arg == u"-P") {
            type = SegmentType::PROCESSOR;
            return index;
        }
        if (_allow_dispatch && arg == u"-B") {
            type = SegmentType::DISPATCH_OUTPUT;
            return index;
        }
        if (_allow_dispatch && arg == u"-E") {
            type = SegmentType::DISPATCH_INPUT;
            return index;
        }
        index++;
    }
    return std::min(args.size(), index);
}


//----------------------------------------------------------------------------
// Load default list of plugins by type.
//----------------------------------------------------------------------------

void ts::ArgsWithPlugins::loadDefaultPlugins(PluginType type, const ts::UString& entry)
{
    // Reference to current list of plugins of that type.
    PluginOptionsVector& options(_plugins[type]);

    // Get default plugins only when none where specified for that type.
    if (options.empty()) {
        UStringVector lines;
        DuckConfigFile::Instance().getValues(entry, lines);
        // Loop on all default plugins for that type.
        for (size_t i = 0; i < lines.size(); ++i) {
            // Got one plugin specification. Parse its arguments.
            PluginOptions opt;
            lines[i].splitShellStyle(opt.args);
            if (!opt.args.empty()) {
                // Found a complete plugin spec.
                opt.name = opt.args.front();
                opt.args.erase(opt.args.begin());
                options.push_back(opt);
            }
        }
    }
}


//----------------------------------------------------------------------------
// Process --list-plugins.
//----------------------------------------------------------------------------

void ts::ArgsWithPlugins::processListPlugins()
{
    // Get requested list plugin flags.
    int op = intValue<int>(u"list-plugins", PluginRepository::LIST_ALL);

    // Clear unused plugin types.
    if (_max_inputs == 0) {
        op &= ~PluginRepository::LIST_INPUT;
    }
    if (_max_plugins == 0) {
        op &= ~PluginRepository::LIST_PACKET;
    }
    if (_max_outputs == 0) {
        op &= ~PluginRepository::LIST_OUTPUT;
    }

    // Build the list of plugins.
    const UString text(PluginRepository::Instance().listPlugins(true, *this, op));

    // Try to page, raw output otherwise.
    OutputPager pager(this);
    if ((getFlags() & HELP_ON_THIS) != 0) {
        // Use this report object.
        info(text);
    }
    else if ((op & (PluginRepository::LIST_COMPACT | PluginRepository::LIST_NAMES)) != 0) {
        // Compact output, no paging, no extra line.
        std::cout << text;
    }
    else if ((getFlags() & NO_EXIT_ON_HELP) == 0 && pager.canPage() && pager.open(true, 0)) {
        // Paginated full output.
        pager.write(text);
        pager.write(u"\n");
        pager.close();
    }
    else {
        // Non-paginated full output.
        std::cout << text << std::endl;
    }

    // Exit application, unless specified otherwise.
    if ((getFlags() & NO_EXIT_ON_HELP) == 0) {
        std::exit(EXIT_SUCCESS);
    }
}

//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------

#include "tsBranchArgs.h"


//----------------------------------------------------------------------------
// Constructors and destructors.
//----------------------------------------------------------------------------

ts::BranchArgs::BranchArgs(const BranchEndPointArgs& branch_begin, const PluginOptionsVector& branch_plugins, const BranchEndPointArgs& branch_end) :
    begin(branch_begin),
    plugins(branch_plugins),
    end(branch_end)
{
}


//----------------------------------------------------------------------------
// Build end-points of branches.
//----------------------------------------------------------------------------

ts::BranchEndPointArgs ts::BranchEndPointArgs::Dispatch(const UString& name)
{
    BranchEndPointArgs end;
    end.dispatch = name;
    return end;
}

ts::BranchEndPointArgs ts::BranchEndPointArgs::DispatchOutput(const UString& name, DispatchOutputMode mode)
{
    BranchEndPointArgs end(Dispatch(name));
    end.output_args.mode = mode;
    return end;
}

ts::BranchEndPointArgs ts::BranchEndPointArgs::DispatchInput(const UString& name, bool first, bool primary)
{
    BranchEndPointArgs end(Dispatch(name));
    end.input_args.first = first;
    end.input_args.primary = primary;
    return end;
}


//----------------------------------------------------------------------------
// Format the descriptions as command line fragments.
//----------------------------------------------------------------------------

ts::UString ts::BranchEndPointArgs::toString(bool begin) const
{
    if (!isDispatch()) {
        return plugin.toString(begin ? PluginType::INPUT : PluginType::OUTPUT);
    }
    UString str(begin ? u"-B " : u"-E ");
    str.append(dispatch.toQuoted());
    if (begin) {
        if (output_args.mode == DispatchOutputMode::LOSSY) {
            str.append(u" --lossy");
        }
        else if (output_args.mode == DispatchOutputMode::DEADLY) {
            str.append(u" --deadly");
        }
    }
    else {
        if (input_args.first) {
            str.append(u" --first");
        }
        if (input_args.primary) {
            str.append(u" --primary");
        }
    }
    return str;
}

ts::UString ts::BranchArgs::toString() const
{
    UString str(begin.toString(true));
    for (const auto& pl : plugins) {
        str.append(u" ");
        str.append(pl.toString(PluginType::PROCESSOR));
    }
    str.append(u" ");
    str.append(end.toString(false));
    return str;
}

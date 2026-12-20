//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------

#include "tstspInputSelector.h"


//----------------------------------------------------------------------------
// Factory.
//----------------------------------------------------------------------------

ts::tsp::InputSelector* ts::tsp::InputSelector::Create(DispatchInputMode mode, size_t input_count, size_t first, size_t primary, cn::milliseconds timeout)
{
    switch (mode) {
        case DispatchInputMode::LIVE:
            return new LiveSelector(input_count, first, primary, timeout);
        case DispatchInputMode::MIX:
            return new MixSelector(input_count);
        case DispatchInputMode::SEQUENTIAL:
        default:
            return new SequentialSelector(input_count, first, primary, timeout);
    }
}


//----------------------------------------------------------------------------
// Base class.
//----------------------------------------------------------------------------

ts::tsp::InputSelector::InputSelector(size_t input_count, size_t first, size_t primary, cn::milliseconds timeout) :
    _input_count(input_count),
    _primary(primary < input_count ? primary : NPOS),
    _timeout(timeout),
    _current(first < input_count ? first : 0)
{
}

ts::tsp::InputSelector::~InputSelector()
{
}

bool ts::tsp::InputSelector::requestSwitch(size_t index)
{
    if (index >= _input_count) {
        return false;
    }
    _requested = index;
    return true;
}

bool ts::tsp::InputSelector::getSwitchEvent(size_t& previous, size_t& next)
{
    const bool switched = _switched;
    previous = _switch_previous;
    next = _switch_next;
    _switched = false;
    return switched;
}

void ts::tsp::InputSelector::switchTo(size_t index)
{
    if (index != _current && index < _input_count) {
        if (!_switched) {
            // Keep the first previous input since last event retrieval.
            _switch_previous = _current;
        }
        _switched = true;
        _switch_next = index;
        _current = index;
    }
}

size_t ts::tsp::InputSelector::nextActive(const std::vector<Status>& status, size_t start) const
{
    for (size_t i = 1; i < _input_count; ++i) {
        const size_t index = (start + i) % _input_count;
        if (!status[index].completed) {
            return index;
        }
    }
    return NPOS;
}

void ts::tsp::InputSelector::selectCurrent(const std::vector<Status>& status, monotonic_time now)
{
    // Process remote switch requests first.
    if (_requested < _input_count) {
        if (!status[_requested].completed) {
            switchTo(_requested);
        }
        _requested = NPOS;
    }

    // If the current input is completed, switch to the next non-completed one.
    if (status[_current].completed) {
        const size_t next = nextActive(status, _current);
        if (next != NPOS) {
            switchTo(next);
        }
        return;
    }

    // Always come back to the primary input when packets are available on it.
    if (_primary != NPOS && _current != _primary && !status[_primary].completed && status[_primary].count > 0) {
        switchTo(_primary);
        return;
    }

    // Receive timeout on current input: switch to next one.
    if (_timeout.count() > 0 && status[_current].count == 0 && now - status[_current].last_received >= _timeout) {
        const size_t next = nextActive(status, _current);
        if (next != NPOS) {
            switchTo(next);
        }
    }
}

cn::milliseconds ts::tsp::InputSelector::maxWait(const std::vector<Status>& status, monotonic_time now) const
{
    if (_timeout.count() <= 0 || _current >= status.size() || status[_current].completed) {
        return cn::milliseconds(-1);
    }
    const auto elapsed = cn::duration_cast<cn::milliseconds>(now - status[_current].last_received);
    return std::max(cn::milliseconds(1), _timeout - elapsed);
}


//----------------------------------------------------------------------------
// Sequential selector.
//----------------------------------------------------------------------------

ts::tsp::SequentialSelector::SequentialSelector(size_t input_count, size_t first, size_t primary, cn::milliseconds timeout) :
    InputSelector(input_count, first, primary, timeout)
{
}

void ts::tsp::SequentialSelector::select(const std::vector<Status>& status, monotonic_time now, std::vector<size_t>& serve, std::vector<size_t>& drain)
{
    serve.clear();
    drain.clear();
    selectCurrent(status, now);
    if (!status[_current].completed) {
        serve.push_back(_current);
    }
}


//----------------------------------------------------------------------------
// Live selector.
//----------------------------------------------------------------------------

ts::tsp::LiveSelector::LiveSelector(size_t input_count, size_t first, size_t primary, cn::milliseconds timeout) :
    InputSelector(input_count, first, primary, timeout)
{
}

void ts::tsp::LiveSelector::select(const std::vector<Status>& status, monotonic_time now, std::vector<size_t>& serve, std::vector<size_t>& drain)
{
    serve.clear();
    drain.clear();
    selectCurrent(status, now);
    for (size_t i = 0; i < _input_count; ++i) {
        if (i == _current) {
            if (!status[i].completed) {
                serve.push_back(i);
            }
        }
        else if (status[i].count > 0) {
            drain.push_back(i);
        }
    }
}


//----------------------------------------------------------------------------
// Mix selector.
//----------------------------------------------------------------------------

ts::tsp::MixSelector::MixSelector(size_t input_count) :
    InputSelector(input_count, 0, NPOS, cn::milliseconds::zero())
{
}

void ts::tsp::MixSelector::select(const std::vector<Status>& status, monotonic_time now, std::vector<size_t>& serve, std::vector<size_t>& drain)
{
    serve.clear();
    drain.clear();
    _requested = NPOS; // ignored in mix mode
    for (size_t i = 0; i < _input_count; ++i) {
        const size_t index = (_next_first + i) % _input_count;
        if (!status[index].completed && status[index].count > 0) {
            serve.push_back(index);
        }
    }
    if (_input_count > 0) {
        _next_first = (_next_first + 1) % _input_count;
    }
}

cn::milliseconds ts::tsp::MixSelector::maxWait(const std::vector<Status>& status, monotonic_time now) const
{
    return cn::milliseconds(-1);
}

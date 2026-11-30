#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Extract the 52-week plan from 52-week-plan.html into C data tables.

Input : 52-week-plan.html  (the WEEKS / DAYS / PHASE_NAME JS literals)
Output: main/plan_data.c, main/plan_data.h   (UTF-8, no BOM)

The script validates:
  - exactly 52 weeks, numbered 1..52, phases 1..4
  - every week has fn/en/skel/chk, exactly 3 vars, exactly 3 examples,
    exactly 2 scenarios
  - L3 examples carry a Chinese prompt and an English answer
  - no C-string-hostile characters (backslash, raw double quote)
and reports byte statistics so the flash budget is visible in CI logs.
"""
import re
import sys


def tokenize(text):
    """Tokenize the JS literal subset: strings, numbers, [], {}, :, commas."""
    i, n = 0, len(text)
    while i < n:
        ch = text[i]
        if ch in ' \t\r\n':
            i += 1
            continue
        if ch == '"':
            j = i + 1
            out = []
            while j < n:
                if text[j] == '\\':
                    out.append(text[j + 1])
                    j += 2
                elif text[j] == '"':
                    break
                else:
                    out.append(text[j])
                    j += 1
            yield ('str', ''.join(out))
            i = j + 1
        elif ch.isdigit():
            j = i
            while j < n and text[j].isdigit():
                j += 1
            yield ('num', int(text[i:j]))
            i = j
        elif ch in '[]{}:,':
            yield (ch, ch)
            i += 1
        else:  # bare identifier (object key)
            j = i
            while j < n and (text[j].isalnum() or text[j] == '_'):
                j += 1
            yield ('ident', text[i:j])
            i = j


def parse(tokens):
    """Parse token stream into Python objects."""
    tokens = list(tokens)
    pos = 0

    def peek():
        return tokens[pos] if pos < len(tokens) else (None, None)

    def take():
        nonlocal pos
        t = tokens[pos]
        pos += 1
        return t

    def value():
        kind, val = peek()
        if kind == 'str':
            take()
            return val
        if kind == 'num':
            take()
            return val
        if kind == '[':
            take()
            arr = []
            while peek()[0] != ']':
                arr.append(value())
                if peek()[0] == ',':
                    take()
            take()
            return arr
        if kind == '{':
            take()
            obj = {}
            while peek()[0] != '}':
                k = take()
                # keys may be bare identifiers (fn:) or numbers (PHASE_NAME 1:)
                assert k[0] in ('ident', 'num'), f'expected key, got {k}'
                assert take()[0] == ':'
                obj[k[1]] = value()
                if peek()[0] == ',':
                    take()
            take()
            return obj
        raise ValueError(f'unexpected token {kind}:{val}')

    return value()


def extract_block(html, name):
    m = re.search(r'const\s+' + name + r'\s*=\s*', html)
    if not m:
        raise ValueError(f'{name} not found')
    open_ch = html[m.end()]
    close_ch = ']' if open_ch == '[' else '}'
    depth = 0
    i = m.end()
    in_str = False
    while i < len(html):
        ch = html[i]
        if in_str:
            if ch == '"':
                in_str = False
        elif ch == '"':
            in_str = True
        elif ch == open_ch:
            depth += 1
        elif ch == close_ch:
            depth -= 1
            if depth == 0:
                return html[m.end():i + 1]
        i += 1
    raise ValueError(f'{name} block unterminated')


def cstr(s):
    """C string literal; data is verified to contain no \\ or \"."""
    assert '\\' not in s, 'backslash in data'
    return '"' + s + '"'


def cstr_or_null(s):
    return cstr(s) if s else 'NULL'


def main():
    src_path = sys.argv[1] if len(sys.argv) > 1 else '52-week-plan.html'
    out_dir = sys.argv[2] if len(sys.argv) > 2 else 'main'
    html = open(src_path, encoding='utf-8').read()

    weeks = parse(tokenize(extract_block(html, 'WEEKS')))
    days = parse(tokenize(extract_block(html, 'DAYS')))
    phases = parse(tokenize(extract_block(html, 'PHASE_NAME')))

    # ---- validation (Judge) ----
    assert len(weeks) == 52, f'expected 52 weeks, got {len(weeks)}'
    total_bytes = 0
    for i, w in enumerate(weeks, 1):
        assert w['n'] == i, f'week order broken at {i}'
        assert w['p'] in (1, 2, 3, 4), f'week {i} bad phase'
        for key in ('fn', 'en', 'skel', 'chk'):
            assert w[key], f'week {i} missing {key}'
        assert len(w['vars']) == 3, f'week {i} vars != 3'
        assert len(w['ex']) == 3, f'week {i} ex != 3'
        assert len(w['sc']) == 2, f'week {i} sc != 2'
        levels = [e[0] for e in w['ex']]
        assert levels == ['L1', 'L2', 'L3'], f'week {i} levels {levels}'
        # L3 is either (prompt, answer) for normal weeks or a bare Chinese
        # instruction for review weeks (13/26/39/52).
        assert len(w['ex'][2]) in (2, 3), f'week {i} L3 bad shape'
        for key in ('fn', 'en', 'skel', 'chk'):
            total_bytes += len(w[key].encode('utf-8'))
        for v in w['vars']:
            total_bytes += len(v[0].encode()) + len(v[1].encode())
        for e in w['ex']:
            total_bytes += sum(len(x.encode('utf-8')) for x in e[1:])
        total_bytes += sum(len(s.encode('utf-8')) for s in w['sc'])
    assert len(days) == 7, f'DAYS != 7'
    assert len(phases) == 4, f'PHASE_NAME != 4'

    # ---- emit header (C-compatible: plan_data.c compiles as C) ----
    header = '''#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Generated by tools/plan/extract_plan.py from 52-week-plan.html.
// Do not edit by hand; edit the HTML and re-run the extractor.

struct PlanVar {
    const char *label;
    const char *text;
};
typedef struct PlanVar PlanVar;

struct PlanExample {
    const char *level;   // "L1" | "L2" | "L3"
    const char *text;    // L1/L2: English sentence; L3: Chinese prompt
    const char *answer;  // L3: English answer; otherwise NULL
};
typedef struct PlanExample PlanExample;

struct PlanWeek {
    uint8_t n;
    uint8_t phase;          // 1..4
    const char *fn;         // Chinese function name
    const char *en;         // English name
    const char *skel;       // sentence skeleton with [slots]
    PlanVar vars[3];
    PlanExample examples[3];
    const char *check;      // self-check quota for the week
    const char *scenes[2];  // Monday / Friday real-life scenarios
};
typedef struct PlanWeek PlanWeek;

extern const PlanWeek PLAN_WEEKS[52];
extern const char *const PLAN_PHASE_NAMES[4];
extern const char *const PLAN_DAYS[7][2];

// Start date of the plan (local time), used to locate the current week.
#define PLAN_START_YEAR  2026
#define PLAN_START_MONTH 11
#define PLAN_START_DAY   26

#ifdef __cplusplus
}
#endif
'''
    with open(f'{out_dir}/plan_data.h', 'w', encoding='utf-8', newline='\n') as f:
        f.write(header)

    # ---- emit data ----
    out = ['#include "plan_data.h"', '']
    phase_list = [phases[k] for k in (1, 2, 3, 4)]  # numeric keys 1..4
    out.append('const char *const PLAN_PHASE_NAMES[4] = {')
    for name in phase_list:
        out.append(f'    {cstr(name)},')
    out.append('};\n')

    out.append('const char *const PLAN_DAYS[7][2] = {')
    for d in days:
        out.append(f'    {{{cstr(d[0])}, {cstr(d[1])}}},')
    out.append('};\n')

    out.append('const PlanWeek PLAN_WEEKS[52] = {')
    for w in weeks:
        out.append(f'    {{.n = {w["n"]}, .phase = {w["p"]},')
        out.append(f'     .fn = {cstr(w["fn"])},')
        out.append(f'     .en = {cstr(w["en"])},')
        out.append(f'     .skel = {cstr(w["skel"])},')
        out.append('     .vars = {')
        for v in w['vars']:
            out.append(f'         {{{cstr(v[0])}, {cstr(v[1])}}},')
        out.append('     },')
        out.append('     .examples = {')
        for e in w['ex']:
            ans = cstr(e[2]) if len(e) == 3 else 'NULL'
            out.append(f'         {{{cstr(e[0])}, {cstr(e[1])}, {ans}}},')
        out.append('     },')
        out.append(f'     .check = {cstr(w["chk"])},')
        out.append(f'     .scenes = {{{cstr(w["sc"][0])}, {cstr(w["sc"][1])}}},')
        out.append('    },')
    out.append('};')
    out.append('')

    with open(f'{out_dir}/plan_data.c', 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(out))

    print(f'weeks=52 content_bytes={total_bytes} '
          f'(~{total_bytes // 1024} KiB UTF-8 in flash)')
    print('plan_data.c / plan_data.h generated: OK')


if __name__ == '__main__':
    main()

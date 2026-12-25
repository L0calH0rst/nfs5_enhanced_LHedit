"""Check the table lfsp/lfsp_defaults.h against config/lfsp.ini and against the places in the code that read it.

Run (in the repo folder):  python lfsp/check_lfsp_defaults.py
Errors (exit code 1):
  - a key of the table is missing in config/lfsp.ini (except old and test keys),
  - the "Default" note in the INI differs from the table value (where it clearly belongs to one key),
  - a value in config/lfsp.ini lies outside min/max of the table,
  - the value at a read site in the code differs from the table value (at run time the code takes the table value,
    so the read site must not claim something else),
  - the start value of a variable that a read site sets directly (`float g_x = 1.5f;` for `g_x = readDamage("X", ...)`,
    also array elements: `int g_a[4] = { 0, 2, 5, 12 };` for `g_a[3] = IniInt(...)`) differs from the table value.
    The variable may be defined in any LFSP source file.
Notes (exit code 0): keys in the INI that the table does not know.
Runs on every build of lfsp.asi and dx11z (CMake target lfsp_check_defaults) and in the release workflow.
"""
import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
S = r'"((?:[^"\\]|\\.)*)"'


def unescape(text):
    return text.replace('\\\\', '\x00').replace('\\"', '"').replace('\x00', '\\')


def read_table():
    src = open(os.path.join(ROOT, 'lfsp', 'lfsp_defaults.h'), encoding='utf-8').read()
    body = src[src.index('kLfspDefaults[] = {'):src.index('};', src.index('kLfspDefaults[] = {'))]
    # join string literals that follow each other ("a" "b")
    body = re.sub(r'"\s*\n\s*"', '', body)
    table = {}
    for m in re.finditer(r'\{\s*' + S + r',\s*' + S + r',\s*' + S + r',\s*' + S + r',\s*' + S + r',\s*([^,]+),\s*' + S + r'\s*\}', body):
        sec, key, value, lo, hi, flags, doc = m.groups()
        table[(sec.lower(), key.lower())] = dict(section=sec, key=key, value=unescape(value), min=lo, max=hi,
                                                 legacy='kLfspLegacy' in flags, derived='kLfspDerived' in flags,
                                                 optional='kLfspOptional' in flags, doc=doc)
    return table


def read_ini():
    values, groups = {}, []
    sec, cur = None, None
    for line in open(os.path.join(ROOT, 'config', 'lfsp.ini'), encoding='utf-8').read().splitlines():
        s = line.strip()
        if s.startswith('['):
            sec, cur = s[1:-1], None
        elif s.startswith(';'):
            if cur is None or cur[1]:
                cur = [s, []]
                groups.append(cur)
            else:
                cur[0] += ' ' + s
        elif not s:
            cur = None
        elif '=' in s and sec:
            k, v = (x.strip() for x in s.split('=', 1))
            values[(sec.lower(), k.lower())] = (sec, k, v)
            if cur is None:
                cur = ['', []]
                groups.append(cur)
            cur[1].append((sec.lower(), k.lower()))
    defaults = {}
    for text, ks in groups:
        m = re.search(r'Defaults?:?\s+(.*?)\s*$', text)
        if not m:
            continue
        if len(ks) == 1:
            defaults[ks[0]] = m[1].rstrip('.')
        else:
            vals = [x.strip().rstrip('.') for x in m[1].split(',')]
            if len(vals) == len(ks):
                defaults.update(zip(ks, vals))
    return values, defaults


def norm(v):
    v = v.strip()
    try:
        return repr(round(float(v), 6))
    except ValueError:
        return v.upper().replace(' ', '')


def lfsp_sources(headers=False):
    """LFSP source files relative to ROOT, with '/' as separator."""
    pats = ['*.cpp', '*.h'] if headers else ['*.cpp']
    found = []
    for p in pats:
        found += glob.glob(os.path.join(ROOT, 'lfsp', p))
    return sorted(os.path.relpath(f, ROOT).replace(os.sep, '/') for f in found)


def code_sites():
    common = [
        (r'(?:GetPrivateProfileIntA|IniInt|ini_int)\(\s*' + S + r',\s*' + S + r',\s*(-?\d+)\s*,', lambda m: (m[1], m[2], m[3])),
        (r'(?:GetPrivateProfileStringA|IniString|ini_string|IniFloat|ini_float)\(\s*' + S + r',\s*' + S + r',\s*' + S, lambda m: (m[1], m[2], m[3])),
        (r'IntMoved\(\s*' + S + r',\s*' + S + r',\s*' + S + r',\s*' + S + r',\s*(-?\d+)\s*,', lambda m: (m[1], m[2], m[5])),
    ]
    lfsp_rules = common + [
        (r'readFloat\(\s*' + S + r',\s*' + S, lambda m: ('Camera', m[1], m[2])),
        (r'readDamage\(\s*' + S + r',\s*' + S, lambda m: ('Damage', m[1], m[2])),
        (r'ReadKey\(ini,\s*' + S + r',\s*' + S + r'(?:,\s*' + S + r')?\)', lambda m: (m[3] or 'General', m[1], m[2])),
    ]
    files = {f: lfsp_rules for f in lfsp_sources() if f not in ('lfsp/weather.cpp', 'lfsp/coverage.cpp', 'lfsp/tiresmoke.cpp')}
    files.update({
        'lfsp/weather.cpp': common + [
            (r'ReadFloat\(ini,\s*' + S + r',\s*' + S, lambda m: ('Weather', m[1], m[2])),
            (r'ReadColour\(ini,\s*' + S + r',\s*' + S, lambda m: ('Weather', m[1], m[2])),
            (r'ReadString\(ini,\s*' + S + r',\s*' + S, lambda m: ('Weather', m[1], m[2])),
            (r'\bwet\(\s*' + S + r',\s*' + S, lambda m: ('Wet', m[1], m[2])),
        ],
        'lfsp/coverage.cpp': common,
        'drivers/dx11/src/driver_config.cpp': common + [
            (r'light_value\(\s*' + S + r',\s*' + S, lambda m: ('Lights', m[1], m[2])),
            (r'water_value\(\s*' + S + r',\s*' + S, lambda m: ('Water', m[1], m[2])),
            (r'parse_hashes\(\s*' + S + r',\s*' + S, lambda m: ('Water', m[1], m[2])),
            (r'car_value\(\s*' + S + r',\s*' + S, lambda m: ('CarReflections', m[1], m[2])),
            (r'ao_value\(\s*' + S + r',\s*' + S, lambda m: ('AmbientOcclusion', m[1], m[2])),
            (r'sun_value\(\s*' + S + r',\s*' + S, lambda m: ('SunShadows', m[1], m[2])),
        ],
    })
    for f, rules in files.items():
        for i, line in enumerate(open(os.path.join(ROOT, f), encoding='utf-8').read().splitlines(), 1):
            if f.endswith('driver_config.cpp') and 'lights_ini' not in line and not re.search(r'(light|water|car|ao|sun)_value|parse_hashes|ini_float', line):
                continue  # nfs5_enhanced.ini [Dx11]
            for rx, fn in rules:
                for m in re.finditer(rx, line):
                    sec, key, d = fn(m)
                    if key != '\\x01':
                        # variable that the read site sets directly: "g_x = read(...);" (also static_cast, + 0.5f)
                        a = re.match(r'\s*(?:[\w:<>]+\s+)?([A-Za-z_]\w*(?:\[\d+\])?)\s*=\s*(?:static_cast<\w+>\()?\s*$',
                                     line[:m.start()])
                        tail = line[m.end():]
                        direct = a and re.match(r'[^;]*\)\s*(?:\+\s*0\.5f\s*\))?\s*;', tail) and \
                            not re.search(r'\)\s*[-*/]|\)\s*\+(?!\s*0\.5f)', tail.split(';')[0])
                        yield sec, key, unescape(d), f'{f}:{i}', a[1] if direct else None


NUM = r'(-?(?:\d+\.?\d*|\.\d+))f?'


def initializer_sites(sites):
    """Start values of variables that a read site sets directly (`g_x = readDamage("Key", ...)`).

    Besides the read site the variable has its own start value (`float g_x = 1.5f;`). It applies as long as the INI
    has not been read, and must not claim something other than the table. Variables that several read sites with
    different keys set, or whose value is converted, are skipped. LFSP variables are searched in all LFSP source
    files (they can be defined in another file than the one that reads them).
    """
    by_file = {}
    for sec, key, d, where, var in sites:
        if var:
            f = where.rsplit(':', 1)[0]
            by_file.setdefault(f, {}).setdefault(var, set()).add((sec, key, where))
    for f, vars_ in by_file.items():
        where_defined = lfsp_sources(headers=True) if f.startswith('lfsp/') else [f]
        lines, origin = [], []
        for g in where_defined:
            for i, line in enumerate(open(os.path.join(ROOT, g), encoding='utf-8').read().splitlines(), 1):
                lines.append(line)
                origin.append(f'{g}:{i}')
        for var, keys in vars_.items():
            if len({(s.lower(), k.lower()) for s, k, _ in keys}) != 1:
                continue
            sec, key, read_at = next(iter(keys))
            # array element: "g_a[3] = read(...)" against "int g_a[4] = { 0, 2, 5, 12 };"
            el = re.fullmatch(r'(\w+)\[(\d+)\]', var)
            if el:
                rx = re.compile(r'\b(?:float|double|int|unsigned|bool|DWORD|UINT|BYTE)\b[^;=()]*?\b' + re.escape(el[1])
                                + r'\s*\[[^\]]*\]\s*=\s*\{([^}]*)\}')
                for line, at in zip(lines, origin):
                    m = rx.search(line)
                    if m and not line.lstrip().startswith('//'):
                        items = [x.strip() for x in m[1].split(',')]
                        n = re.fullmatch(NUM, items[int(el[2])]) if int(el[2]) < len(items) else None
                        if n:
                            yield sec, key, n[1], at, read_at
                continue
            # declaration with the type in front, also in lists: "float g_a = 1.0f, g_b = 2.0f;"
            rx = re.compile(r'(?:\b(?:float|double|int|unsigned|bool|DWORD|UINT|BYTE|auto)\b[^;=()]*?|,\s*)\b'
                            + re.escape(var) + r'\s*=\s*' + NUM + r'\s*[,;]')
            for line, at in zip(lines, origin):
                if line.lstrip().startswith('//'):
                    continue
                m = rx.search(line)
                if m:
                    yield sec, key, m[1], at, read_at


def main():
    table = read_table()
    values, defaults = read_ini()
    errors, notes = [], []
    for k, t in table.items():
        name = f"[{t['section']}] {t['key']}"
        if k not in values:
            if not (t['legacy'] or t['optional']):
                errors.append(f'{name}: missing in config/lfsp.ini (table {t["value"]!r})')
            continue
        want = t['doc'] if t['derived'] else t['value']
        if k in defaults and norm(defaults[k]) != norm(want):
            errors.append(f'{name}: INI says "Default {defaults[k]}", table {want!r}')
        v = values[k][2]
        if t['min'] and t['max']:
            try:
                x = float(v)
                if x < float(t['min']) - 1e-6 or x > float(t['max']) + 1e-6:
                    errors.append(f'{name} = {v} lies outside {t["min"]} to {t["max"]}')
            except ValueError:
                pass
    for k, (sec, key, v) in values.items():
        if k not in table and sec.lower() != 'windows':
            notes.append(f'[{sec}] {key}: in the INI, but not in the table')
    sites = list(code_sites())
    for sec, key, d, where, _ in sites:
        t = table.get((sec.lower(), key.lower()))
        if t is None:
            notes.append(f'{where}: [{sec}] {key} not in the table (value at the read site {d!r})')
        elif norm(d) != norm(t['value']):
            errors.append(f'{where}: [{sec}] {key} read site {d!r}, table {t["value"]!r}')
    for sec, key, d, where, read_at in initializer_sites(sites):
        t = table.get((sec.lower(), key.lower()))
        if t is not None and not t['derived'] and norm(d) != norm(t['value']):
            errors.append(f'{where}: [{sec}] {key} start value of the variable {d!r}, table {t["value"]!r} '
                          f'(read in {read_at})')
    for n in notes:
        print('Note:', n)
    for e in errors:
        print('ERROR:', e)
    print(f'{len(table)} keys in the table, {len(errors)} errors, {len(notes)} notes')
    return 1 if errors else 0


if __name__ == '__main__':
    sys.exit(main())

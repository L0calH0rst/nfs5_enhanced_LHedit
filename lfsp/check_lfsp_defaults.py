"""Prüft die Tabelle lfsp/lfsp_defaults.h gegen config/lfsp.ini und gegen die Lesestellen im Code.

Aufruf (im Repo-Ordner):  python lfsp/check_lfsp_defaults.py
Fehler (Rückgabe 1):
  - Schlüssel der Tabelle fehlt in config/lfsp.ini (außer alten und Test-Schlüsseln),
  - "Default"-Angabe der INI weicht vom Tabellenwert ab (soweit sie einem Schlüssel eindeutig zuzuordnen ist),
  - Wert in config/lfsp.ini liegt außerhalb min/max der Tabelle,
  - Wert an einer Lesestelle im Code weicht vom Tabellenwert ab (der Code nimmt zur Laufzeit den Tabellenwert,
    die Lesestelle soll nicht etwas anderes behaupten),
  - Startwert einer Variablen, die eine Lesestelle direkt belegt (`float g_x = 1.5f;` zu `g_x = readDamage("X", ...)`,
    auch Array-Elemente: `int g_a[4] = { 0, 2, 5, 12 };` zu `g_a[3] = IniInt(...)`),
    weicht vom Tabellenwert ab.
Hinweise (Rückgabe 0): Schlüssel in der INI, die die Tabelle nicht kennt.
Läuft bei jedem Build von lfsp.asi und dx11z (CMake-Ziel lfsp_check_defaults) und im Release-Workflow.
"""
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
    # aufeinanderfolgende Literale verketten ("a" "b")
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


def code_sites():
    common = [
        (r'(?:GetPrivateProfileIntA|IniInt|ini_int)\(\s*' + S + r',\s*' + S + r',\s*(-?\d+)\s*,', lambda m: (m[1], m[2], m[3])),
        (r'(?:GetPrivateProfileStringA|IniString|ini_string)\(\s*' + S + r',\s*' + S + r',\s*' + S, lambda m: (m[1], m[2], m[3])),
        (r'IntMoved\(\s*' + S + r',\s*' + S + r',\s*' + S + r',\s*' + S + r',\s*(-?\d+)\s*,', lambda m: (m[1], m[2], m[5])),
    ]
    files = {
        'lfsp/lfsp.cpp': common + [
            (r'readFloat\(\s*' + S + r',\s*' + S, lambda m: ('Camera', m[1], m[2])),
            (r'readDamage\(\s*' + S + r',\s*' + S, lambda m: ('Damage', m[1], m[2])),
            (r'ReadKey\(ini,\s*' + S + r',\s*' + S + r'(?:,\s*' + S + r')?\)', lambda m: (m[3] or 'General', m[1], m[2])),
        ],
        'lfsp/weather.cpp': common + [
            (r'ReadFloat\(ini,\s*' + S + r',\s*' + S, lambda m: ('Weather', m[1], m[2])),
            (r'ReadColour\(ini,\s*' + S + r',\s*' + S, lambda m: ('Weather', m[1], m[2])),
            (r'ReadString\(ini,\s*' + S + r',\s*' + S, lambda m: ('Weather', m[1], m[2])),
            (r'\bwet\(\s*' + S + r',\s*' + S, lambda m: ('Wet', m[1], m[2])),
        ],
        'lfsp/coverage.cpp': common,
        'drivers/dx11/src/driver.cpp': common + [
            (r'light_value\(\s*' + S + r',\s*' + S, lambda m: ('Lights', m[1], m[2])),
            (r'water_value\(\s*' + S + r',\s*' + S, lambda m: ('Water', m[1], m[2])),
            (r'parse_hashes\(\s*' + S + r',\s*' + S, lambda m: ('Water', m[1], m[2])),
            (r'car_value\(\s*' + S + r',\s*' + S, lambda m: ('CarReflections', m[1], m[2])),
            (r'ao_value\(\s*' + S + r',\s*' + S, lambda m: ('AmbientOcclusion', m[1], m[2])),
        ],
    }
    for f, rules in files.items():
        for i, line in enumerate(open(os.path.join(ROOT, f), encoding='utf-8').read().splitlines(), 1):
            if f.endswith('driver.cpp') and 'lights_ini' not in line and not re.search(r'(light|water|car|ao)_value|parse_hashes', line):
                continue  # nfs5_enhanced.ini [Dx11]
            for rx, fn in rules:
                for m in re.finditer(rx, line):
                    sec, key, d = fn(m)
                    if key != '\\x01':
                        # Variable, die die Lesestelle direkt belegt: "g_x = read(...);" (auch static_cast, + 0.5f)
                        a = re.match(r'\s*(?:[\w:<>]+\s+)?([A-Za-z_]\w*(?:\[\d+\])?)\s*=\s*(?:static_cast<\w+>\()?\s*$',
                                     line[:m.start()])
                        tail = line[m.end():]
                        direct = a and re.match(r'[^;]*\)\s*(?:\+\s*0\.5f\s*\))?\s*;', tail) and \
                            not re.search(r'\)\s*[-*/]|\)\s*\+(?!\s*0\.5f)', tail.split(';')[0])
                        yield sec, key, unescape(d), f'{f}:{i}', a[1] if direct else None


NUM = r'(-?(?:\d+\.?\d*|\.\d+))f?'


def initializer_sites(sites):
    """Startwerte von Variablen, die eine Lesestelle direkt belegt (`g_x = readDamage("Key", ...)`).

    Die Variable hat neben der Lesestelle einen eigenen Startwert (`float g_x = 1.5f;`). Er gilt, solange die INI
    noch nicht gelesen ist, und darf nicht etwas anderes behaupten als die Tabelle. Variablen, die mehrere Lesestellen
    mit verschiedenen Schlüsseln belegen, oder deren Wert umgerechnet wird, werden übersprungen.
    """
    by_file = {}
    for sec, key, d, where, var in sites:
        if var:
            f = where.rsplit(':', 1)[0]
            by_file.setdefault(f, {}).setdefault(var, set()).add((sec, key, where))
    for f, vars_ in by_file.items():
        lines = open(os.path.join(ROOT, f), encoding='utf-8').read().splitlines()
        for var, keys in vars_.items():
            if len({(s.lower(), k.lower()) for s, k, _ in keys}) != 1:
                continue
            sec, key, read_at = next(iter(keys))
            # Element eines Arrays: "g_a[3] = read(...)" gegen "int g_a[4] = { 0, 2, 5, 12 };"
            el = re.fullmatch(r'(\w+)\[(\d+)\]', var)
            if el:
                rx = re.compile(r'\b(?:float|double|int|unsigned|bool|DWORD|UINT|BYTE)\b[^;=()]*?\b' + re.escape(el[1])
                                + r'\s*\[[^\]]*\]\s*=\s*\{([^}]*)\}')
                for i, line in enumerate(lines, 1):
                    m = rx.search(line)
                    if m and not line.lstrip().startswith('//'):
                        items = [x.strip() for x in m[1].split(',')]
                        n = re.fullmatch(NUM, items[int(el[2])]) if int(el[2]) < len(items) else None
                        if n:
                            yield sec, key, n[1], f'{f}:{i}', read_at
                continue
            # Deklaration mit Typ davor, auch in Listen: "float g_a = 1.0f, g_b = 2.0f;"
            rx = re.compile(r'(?:\b(?:float|double|int|unsigned|bool|DWORD|UINT|BYTE|auto)\b[^;=()]*?|,\s*)\b'
                            + re.escape(var) + r'\s*=\s*' + NUM + r'\s*[,;]')
            for i, line in enumerate(lines, 1):
                if line.lstrip().startswith('//'):
                    continue
                m = rx.search(line)
                if m:
                    yield sec, key, m[1], f'{f}:{i}', read_at


def main():
    table = read_table()
    values, defaults = read_ini()
    errors, notes = [], []
    for k, t in table.items():
        name = f"[{t['section']}] {t['key']}"
        if k not in values:
            if not (t['legacy'] or t['optional']):
                errors.append(f'{name}: fehlt in config/lfsp.ini (Tabelle {t["value"]!r})')
            continue
        want = t['doc'] if t['derived'] else t['value']
        if k in defaults and norm(defaults[k]) != norm(want):
            errors.append(f'{name}: INI sagt "Default {defaults[k]}", Tabelle {want!r}')
        v = values[k][2]
        if t['min'] and t['max']:
            try:
                x = float(v)
                if x < float(t['min']) - 1e-6 or x > float(t['max']) + 1e-6:
                    errors.append(f'{name} = {v} liegt außerhalb {t["min"]} bis {t["max"]}')
            except ValueError:
                pass
    for k, (sec, key, v) in values.items():
        if k not in table and sec.lower() != 'windows':
            notes.append(f'[{sec}] {key}: in der INI, aber nicht in der Tabelle')
    sites = list(code_sites())
    for sec, key, d, where, _ in sites:
        t = table.get((sec.lower(), key.lower()))
        if t is None:
            notes.append(f'{where}: [{sec}] {key} nicht in der Tabelle (Wert an der Lesestelle {d!r})')
        elif norm(d) != norm(t['value']):
            errors.append(f'{where}: [{sec}] {key} Lesestelle {d!r}, Tabelle {t["value"]!r}')
    for sec, key, d, where, read_at in initializer_sites(sites):
        t = table.get((sec.lower(), key.lower()))
        if t is not None and not t['derived'] and norm(d) != norm(t['value']):
            errors.append(f'{where}: [{sec}] {key} Startwert der Variablen {d!r}, Tabelle {t["value"]!r} '
                          f'(gelesen in {read_at})')
    for n in notes:
        print('Hinweis:', n)
    for e in errors:
        print('FEHLER:', e)
    print(f'{len(table)} Schluessel in der Tabelle, {len(errors)} Fehler, {len(notes)} Hinweise')
    return 1 if errors else 0


if __name__ == '__main__':
    sys.exit(main())

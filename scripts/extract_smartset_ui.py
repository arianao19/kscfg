#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Extract keyboard artwork, key geometry and token catalogs from the official
Kinesis SmartSet apps (KinesisCorporation/SmartSetApps, GPL-3.0) into data/ui/.

Reads the Lazarus sources only (never modifies them). Python 3 stdlib only.

  python3 -I scripts/extract_smartset_ui.py [--src SmartSetApps] [--out data/ui] [--check]

--check regenerates in memory and exits 1 if any committed file differs/is missing.
"""
import argparse
import os
import re
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OS_BUILDS = ('win', 'mac', 'linux')
DEFINES = {'win': {'WIN32', 'MSWINDOWS', 'WINDOWS'}, 'mac': {'DARWIN', 'UNIX'}, 'linux': {'LINUX', 'UNIX'}}


class Fail(Exception):
    pass


# ---------------------------------------------------------------- LFM parsing

class Obj:
    def __init__(self, name, typ, line, parent):
        self.name, self.typ, self.line, self.parent = name, typ, line, parent
        self.props = {}
        self.children = []

    def get(self, key, default=None):
        v = self.props.get(key)
        return default if v is None else v[0]

    def int(self, key, default=0):
        v = self.get(key)
        return default if v is None else int(v)


def parse_lfm(path):
    with open(path, encoding='utf-8', errors='surrogateescape') as f:
        lines = f.read().split('\n')
    objre = re.compile(r'^(object|inherited|inline)\s+(\w*)\s*:\s*(\w+)')
    root, stack, i = None, [], 0
    while i < len(lines):
        s = lines[i].strip()
        lineno = i + 1
        i += 1
        if not s:
            continue
        m = objre.match(s)
        if m:
            o = Obj(m.group(2), m.group(3), lineno, stack[-1] if stack else None)
            if stack:
                stack[-1].children.append(o)
            else:
                root = o
            stack.append(o)
            continue
        if s == 'end':
            stack.pop()
            continue
        key, sep, val = s.partition(' =')
        if not sep:
            raise Fail('%s:%d: unparsed line %r' % (path, lineno, s))
        val = val.strip()
        if val.startswith('{') and not val.endswith('}'):
            buf = [val[1:]]
            while True:
                t = lines[i].strip()
                i += 1
                if t.endswith('}'):
                    buf.append(t[:-1])
                    break
                buf.append(t)
            val = ('HEX', ''.join(''.join(buf).split()))
        elif val.startswith('{'):
            val = ('HEX', ''.join(val[1:-1].split()))
        elif val.startswith('(') and not val.endswith(')'):
            buf = [val[1:]]
            while True:
                t = lines[i].strip()
                i += 1
                if t.endswith(')'):
                    buf.append(t[:-1])
                    break
                buf.append(t)
            val = ('LIST', buf)
        elif val.startswith('<') and not val.endswith('>'):
            depth, buf = 1, []
            while depth:
                t = lines[i].strip()
                i += 1
                if t.endswith('= <'):
                    depth += 1
                elif t.endswith('end>') or t == '>':
                    depth -= 1
                buf.append(t)
            val = ('COLL', buf)
        else:
            if val == '':
                val = lines[i].strip()
                i += 1
            while val.endswith('+'):
                val = val + ' ' + lines[i].strip()
                i += 1
        stack[-1].props[key] = (val, lineno)
    if stack:
        raise Fail('%s: unbalanced object/end' % path)
    return root


def walk(o):
    yield o
    for c in o.children:
        yield from walk(c)


def abspos(o):
    """Top-left in form client coordinates (sum of Left/Top up to, excluding, the form)."""
    x = y = 0
    p = o
    while p.parent is not None:
        x += p.int('Left')
        y += p.int('Top')
        p = p.parent
    return x, y


def find(root, name):
    for o in walk(root):
        if o.name == name:
            return o
    raise Fail('object %s not found' % name)


def lfm_str(v):
    """Decode an LFM string expression: 'ab'#13'c' + 'd'."""
    if v is None:
        return ''
    out, i = [], 0
    while i < len(v):
        c = v[i]
        if c == "'":
            j = i + 1
            while True:
                k = v.index("'", j)
                if k + 1 < len(v) and v[k + 1] == "'":
                    out.append(v[j:k] + "'")
                    j = k + 2
                    continue
                out.append(v[j:k])
                i = k + 1
                break
        elif c == '#':
            m = re.match(r'#(\$[0-9A-Fa-f]+|\d+)', v[i:])
            n = m.group(1)
            out.append(chr(int(n[1:], 16) if n[0] == '$' else int(n)))
            i += len(m.group(0))
        else:
            i += 1
    return ''.join(out)


def picture(obj, src_rel):
    pd = obj.props.get('Picture.Data')
    if pd is None:
        raise Fail('%s has no Picture.Data' % obj.name)
    b = bytes.fromhex(pd[0][1])
    n = b[0]
    cls = b[1:1 + n].decode('ascii')
    size = struct.unpack('<I', b[1 + n:5 + n])[0]
    data = b[5 + n:]
    if size != len(data):
        raise Fail('%s: Picture.Data size %d != payload %d' % (obj.name, size, len(data)))
    if data[:8] == b'\x89PNG\r\n\x1a\n':
        ext = 'png'
        w, h = struct.unpack('>II', data[16:24])
    elif data[:2] == b'\xff\xd8':
        ext = 'jpg'
        w, h = jpeg_size(data)
    else:
        raise Fail('%s: unknown image payload' % obj.name)
    return dict(cls=cls, data=data, ext=ext, w=w, h=h, line=pd[1], src=src_rel)


def jpeg_size(d):
    i = 2
    while i < len(d):
        if d[i] != 0xFF:
            raise Fail('bad jpeg marker')
        m = d[i + 1]
        if m in (0xD8, 0x01) or 0xD0 <= m <= 0xD7:
            i += 2
            continue
        ln = struct.unpack('>H', d[i + 2:i + 4])[0]
        if m in (0xC0, 0xC1, 0xC2, 0xC3, 0xC5, 0xC6, 0xC7, 0xC9, 0xCA, 0xCB, 0xCD, 0xCE, 0xCF):
            h, w = struct.unpack('>HH', d[i + 5:i + 9])
            return w, h
        i += 2 + ln
    raise Fail('jpeg without SOF')


# ------------------------------------------------------- Pascal mini-evaluator

TOK = re.compile(r"""
  (?P<ws>\s+) | (?P<com>//[^\n]*|\{(?!\$)[^}]*\}|\(\*.*?\*\)) |
  (?P<dir>\{\$[^}]*\}) |
  (?P<str>(?:'(?:[^']|'')*'|\#\$[0-9A-Fa-f]+|\#\d+)+) |
  (?P<num>\$[0-9A-Fa-f]+|\d+) |
  (?P<id>[A-Za-z_][A-Za-z0-9_]*) |
  (?P<op>:=|<>|<=|>=|[=<>+\-*/(),;\[\].:])
""", re.X | re.S)


def tokenize(text, first_line, os_build):
    """Tokens (kind, value, line) after {$ifdef} evaluation for os_build."""
    defs = DEFINES[os_build]
    out, stack, pos, line = [], [], 0, first_line
    while pos < len(text):
        m = TOK.match(text, pos)
        if not m:
            raise Fail('tokenize error at line %d: %r' % (line, text[pos:pos + 30]))
        kind = m.lastgroup
        val = m.group(kind)
        if kind == 'dir':
            d = val[2:-1].split()
            word = d[0].upper()
            if word == 'IFDEF':
                stack.append(d[1].upper() in defs)
            elif word == 'IFNDEF':
                stack.append(d[1].upper() not in defs)
            elif word == 'ELSE':
                stack[-1] = not stack[-1]
            elif word == 'ENDIF':
                stack.pop()
            else:
                raise Fail('unsupported directive %s at line %d' % (val, line))
        elif kind not in ('ws', 'com') and all(stack):
            if kind == 'str':
                out.append(('str', pas_string(val), line))
            elif kind == 'num':
                out.append(('num', int(val[1:], 16) if val[0] == '$' else int(val), line))
            elif kind == 'id':
                out.append(('id', val, line))
            else:
                out.append(('op', val, line))
        line += val.count('\n')
        pos = m.end()
    if stack:
        raise Fail('unterminated $ifdef')
    return out


def pas_string(v):
    return lfm_str(v)


class Sym:
    """Symbolic VK constant (value unknown to us) with an integer offset."""

    def __init__(self, name, off=0):
        self.name, self.off = name, off

    def __str__(self):
        return self.name if not self.off else '%s+%d' % (self.name, self.off)

    def __eq__(self, o):
        return isinstance(o, Sym) and (self.name, self.off) == (o.name, o.off)

    def __hash__(self):
        return hash((self.name, self.off))


TKEY_ARGS = ('key', 'value', 'display', 'save', 'multi', 'shifted', 'unicode', 'show_shifted',
             'modifiers', 'write_down_up', 'diff_press_rel', 'display_size', 'font', 'other_display',
             'search', 'image', 'updown')
TKEY_DEFAULTS = ('', '', '', '', '', False, False, '', True, False, 0, '', '', '', '', 'ksNone')
# LCLType values needed for loops only (VK_A..VK_Z are ASCII 'A'..'Z').
LCL_VK = {'VK_A': 65, 'VK_Z': 90}


class Interp:
    def __init__(self, toks, consts, app):
        self.t, self.i, self.consts, self.app = toks, 0, consts, app
        self.vars = {}
        self.keys = []
        self.comment = ''

    def peek(self, k=0):
        return self.t[self.i + k] if self.i + k < len(self.t) else ('eof', None, 0)

    def is_(self, val, k=0):
        tok = self.peek(k)
        return tok[0] in ('op', 'id') and str(tok[1]).lower() == val

    def eat(self, val=None):
        tok = self.peek()
        if val is not None and not self.is_(val):
            raise Fail('expected %r got %r at line %d' % (val, tok[1], tok[2]))
        self.i += 1
        return tok

    # statements; execute flag false = parse only
    def stmt(self, ex):
        if self.is_('begin'):
            self.eat()
            while not self.is_('end'):
                self.stmt(ex)
                if self.is_(';'):
                    self.eat()
            self.eat('end')
        elif self.is_('if'):
            self.eat()
            c = self.expr(ex)
            self.eat('then')
            self.stmt(ex and bool(c))
            if self.is_('else'):
                self.eat()
                self.stmt(ex and not c)
        elif self.is_('for'):
            self.eat()
            var = self.eat()[1]
            self.eat(':=')
            lo = self.expr(ex)
            self.eat('to')
            hi = self.expr(ex)
            self.eat('do')
            body = self.i
            if not ex:
                self.stmt(False)
                return
            lo, hi = self.num(lo), self.num(hi)
            for v in range(lo, hi + 1):
                self.vars[var.lower()] = v
                self.i = body
                self.stmt(True)
            if lo > hi:
                self.stmt(False)
        elif self.is_(';') or self.is_('end'):
            return
        else:
            name = self.designator()
            if self.is_(':='):
                self.eat()
                v = self.expr(ex)
                if ex:
                    self.vars[name.lower()] = v
            elif self.is_('('):
                args = self.args(ex)
                if ex:
                    self.call_stmt(name, args)
            else:
                if ex:
                    self.call_stmt(name, [])

    def call_stmt(self, name, args):
        n = name.lower().replace('self.', '')
        if n == 'configkeys.add':
            self.keys.append(args[0])
        elif n == 'configkeys.clear':
            self.keys.clear()
        elif n == 'configkeys.addlist':
            self.keys.extend(args[0])
        else:
            raise Fail('unsupported call %s' % name)

    def designator(self):
        parts = [self.eat()[1]]
        while self.is_('.'):
            self.eat()
            parts.append(self.eat()[1])
        return '.'.join(parts)

    def args(self, ex):
        self.eat('(')
        out = []
        while not self.is_(')'):
            out.append(self.expr(ex))
            if self.is_(','):
                self.eat()
        self.eat(')')
        return out

    def num(self, v):
        if isinstance(v, Sym):
            if v.name in LCL_VK:
                return LCL_VK[v.name] + v.off
            raise Fail('numeric value of %s unknown' % v)
        return int(v)

    def expr(self, ex):
        a = self.simple(ex)
        while True:
            if self.is_('='):
                self.eat()
                b = self.simple(ex)
                a = ex and a == b
            elif self.is_('<>'):
                self.eat()
                b = self.simple(ex)
                a = ex and a != b
            elif self.is_('in'):
                self.eat()
                b = self.simple(ex)
                a = ex and a in b
            else:
                return a

    def simple(self, ex):
        a = self.term(ex)
        while True:
            if self.is_('+'):
                self.eat()
                b = self.term(ex)
                if ex:
                    if isinstance(a, Sym):
                        a = Sym(a.name, a.off + self.num(b))
                    else:
                        a = a + b
            elif self.is_('-'):
                self.eat()
                b = self.term(ex)
                if ex:
                    a = Sym(a.name, a.off - b) if isinstance(a, Sym) else a - b
            elif self.is_('or'):
                self.eat()
                b = self.term(ex)
                a = ex and (a or b)
            else:
                return a

    def term(self, ex):
        a = self.factor(ex)
        while self.is_('and') or self.is_('*'):
            op = self.eat()[1].lower()
            b = self.factor(ex)
            if ex:
                a = (a and b) if op == 'and' else a * b
        return a

    def factor(self, ex):
        tok = self.peek()
        if self.is_('not'):
            self.eat()
            return ex and not self.factor(ex)
        if self.is_('('):
            self.eat()
            v = self.expr(ex)
            self.eat(')')
            return v
        if self.is_('['):
            self.eat()
            out = []
            while not self.is_(']'):
                out.append(self.expr(ex))
                if self.is_(','):
                    self.eat()
            self.eat(']')
            return out
        if self.is_('-'):
            self.eat()
            v = self.factor(ex)
            return -v if ex else None
        if tok[0] in ('str', 'num'):
            self.eat()
            return tok[1]
        if tok[0] == 'id':
            name = self.designator()
            line = tok[2]
            if self.is_('('):
                args = self.args(ex)
                return self.call(name, args, line) if ex else None
            return self.ident(name, line) if ex else None
        raise Fail('unexpected token %r at line %d' % (tok[1], tok[2]))

    def call(self, name, a, line):
        n = name.lower()
        if n == 'tkey.create':
            d = dict(zip(TKEY_ARGS, list(a) + list(TKEY_DEFAULTS[len(a) - 2:])))
            if isinstance(d['key'], int):
                if not 65 <= d['key'] <= 90:
                    raise Fail('numeric key %r at line %d' % (d['key'], line))
                d['key'] = Sym('VK_' + chr(d['key']))
            # TKey.Create defaults (u_keys.pas): empty display/save fall back to value;
            # empty OtherDisplayText falls back to the raw display argument.
            d['other_display'] = d['other_display'] or d['display']
            d['display'] = d['display'] or d['value']
            d['save'] = d['save'] or d['value']
            d['line'] = line
            d['comment'] = self.comment_at(line)
            return d
        if n == 'isgen2device':
            return a[0] in ('APPL_ADV360',)
        if n == 'unicodetoutf8':
            return chr(a[0])
        if n == 'chr':
            return chr(self.num(a[0]))
        if n == 'lowercase':
            return a[0].lower()
        if n == 'uppercase':
            return a[0].upper()
        if n == 'inttostr':
            return str(a[0])
        if n == 'format':
            m = re.fullmatch(r'%\.(\d)d', a[0])
            if not m:
                raise Fail('unsupported Format %r' % a[0])
            return '%0*d' % (int(m.group(1)), a[1][0])
        if n == 'getconfigkeys':
            raise Fail('nested GetConfigKeys unsupported')
        raise Fail('unsupported function %s at line %d' % (name, line))

    def ident(self, name, line):
        n = name.lower()
        if n in self.vars:
            return self.vars[n]
        if n in ('true', 'false'):
            return n == 'true'
        if n == 'tkeylist.create':
            return 'TKeyList'
        if n == 'gapplication':
            return self.app
        if n == 'canuseunicode':
            return self.consts['__unicode__']
        if name.startswith('APPL_'):
            return name
        if name in self.consts:
            return self.consts[name]
        if name.startswith('VK_') or name.startswith('ks'):
            return Sym(name)
        raise Fail('unknown identifier %s at line %d' % (name, line))

    def comment_at(self, line):
        return self.comments.get(line, '')


def const_table(text):
    consts = {}
    for m in re.finditer(r"^\s*([A-Z][A-Z0-9_]+)\s*=\s*('(?:[^']|'')*'|-?\d+)\s*;", text, re.M):
        v = m.group(2)
        if m.group(1).startswith('VK_'):
            continue  # VK constants stay symbolic (compared by name; see vk_unique)
        consts.setdefault(m.group(1), pas_string(v) if v.startswith("'") else int(v))
    return consts


def group_comments(lines, start, end):
    """Map line -> nearest preceding standalone // comment (group label)."""
    out, cur = {}, ''
    for ln in range(start, end + 1):
        s = lines[ln - 1].strip()
        m = re.match(r'^//\s*(.*)$', s)
        if m and 'ConfigKeys' not in s and 'TKey.Create' not in s and m.group(1):
            cur = m.group(1).strip()
        out[ln] = cur
    return out


def config_keys(src, app, os_build):
    path = os.path.join(src, 'Common', 'u_const.pas')
    with open(path, encoding='utf-8', errors='surrogateescape') as f:
        text = f.read()
    lines = text.split('\n')
    hits = [i + 1 for i, l in enumerate(lines) if re.match(r'^function GetConfigKeys\s*:', l)]
    if not hits:
        raise Fail('GetConfigKeys implementation not found')
    start = hits[-1]
    b = next(i for i in range(start, len(lines)) if lines[i - 1].strip() == 'begin')
    depth, end = 0, None
    for i in range(b, len(lines) + 1):
        for w in re.findall(r'\b(begin|end|case|try)\b', re.sub(r"//.*|'[^']*'", '', lines[i - 1]).lower()):
            depth += 1 if w in ('begin', 'case', 'try') else -1
        if depth == 0:
            end = i
            break
    body = '\n'.join(lines[b - 1:end])
    consts = const_table(text)
    consts['__unicode__'] = (os_build == 'win')  # CanUseUnicode: Win32MajorVersion>=10 (u_const.pas)
    it = Interp(tokenize(body, b, os_build), consts, app)
    it.comments = group_comments(lines, b, end)
    it.stmt(True)
    return it.keys, (start, end)


# ---------------------------------------------------- layer builders (KBKeys)

LAYER_RE = re.compile(r'TKBKey\.Create\(GetKeyConfig\(\s*(VK_\w+)\s*\),\s*(\d+)\s*'
                      r'(?:,\s*(true|false)\s*)?(?:,\s*(true|false)\s*)?(?:,\s*GetKeyConfig\(\s*(VK_\w+)\s*\)\s*)?\)\)', re.I)


def layer_builder(src, func):
    path = os.path.join(src, 'Common', 'u_key_service.pas')
    with open(path, encoding='utf-8', errors='surrogateescape') as f:
        lines = f.read().split('\n')
    start = next((i + 1 for i, l in enumerate(lines) if l.startswith('function TKeyService.%s:' % func)), None)
    if start is None:
        raise Fail('layer builder %s not found' % func)
    keys, edges = [], []
    skip = False
    for ln in range(start, len(lines) + 1):
        l = lines[ln - 1]
        if l.startswith('end;'):
            break
        st = l.strip()
        # Only conditional in the builders (GetQwertyTopLayerAdv2): pedal keys differ when hosted by the
        # "Kinesis App" master (GMasterAppId=APPL_KINESIS_APP, never assigned in this repo). Standalone
        # apps leave GMasterAppId=0, so the else-branch applies.
        if re.match(r'if \(GMasterAppId = APPL_KINESIS_APP\) then$', st):
            skip = True
            continue
        if skip and st == 'else':
            skip = False
            continue
        if st.startswith('if ') or st.startswith('{$'):
            raise Fail('u_key_service.pas:%d unsupported conditional in layer builder' % ln)
        if skip:
            continue
        if l.strip().startswith('//') or ('KBKeyList.Add' not in l and 'EdgeKeyList.Add' not in l):
            continue
        m = LAYER_RE.search(l)
        if not m:
            raise Fail('u_key_service.pas:%d unparsed layer key %r' % (ln, l.strip()))
        (keys if 'KBKeyList.Add' in l else edges).append(dict(orig=m.group(1), idx=int(m.group(2)),
                         can_edit=(m.group(3) or 'true').lower() == 'true',
                         can_macro=(m.group(4) or 'true').lower() == 'true',
                         pos=m.group(5) or m.group(1), line=ln))
    return keys, edges, start


# --------------------------------------------------------------- family table

ADV360_LAYERS = [('base', 'GetBaseLayerAdv360', '<base>'), ('keypad', 'GetKPLayerAdv360', '<keypad>'),
                 ('fn1', 'GetFN1LayerAdv360', '<function1>'), ('fn2', 'GetFN2LayerAdv360', '<function2>'),
                 ('fn3', 'GetFN3LayerAdv360', '<function3>')]

FAMILIES = [
    dict(id='adv360', app='APPL_ADV360', lfm='SmartSetAdv360/u_form_main_adv360.lfm',
         form_pas='SmartSetAdv360/u_form_main_adv360.pas', key_type='TLabelBox', key_name=r'lbRow\d+_\d+|lbPedal', origin='imgKeyboardLayout',
         images=[('imgKeyboardLayout', 'background'), ('imgPedal', 'pedal')],
         layers=ADV360_LAYERS, style='gen2',
         save='Common/u_key_service.pas:ConvertToTextFileFmt', load='Common/u_key_service.pas:ConvertFromTextFileFmt',
         files='v-Drive layouts/layout<N>.txt (N=profile 1..9), lighting/led<N>.txt; profile from settings/settings.txt '
               '(u_form_main_adv360.pas FILE_LAYOUT+N+".txt"; u_const.pas FILE_LAYOUT/GLayoutFilePath)'),
    dict(id='advantage2', app='APPL_ADV2', lfm='SmartSetAdv2/u_form_main_adv2.lfm',
         form_pas='SmartSetAdv2/u_form_main_adv2.pas', key_type='TPanelBtn', key_name=r'btn\w+', origin=None, images=[],
         layers=[('qwerty_top', 'GetQwertyTopLayerAdv2', ''), ('qwerty_keypad', 'GetQwertyBotLayerAdv2', 'kp-'),
                 ('dvorak_top', 'GetDvorakTopLayerAdv2', ''), ('dvorak_keypad', 'GetDvorakBotLayerAdv2', 'kp-')],
         style='adv2',
         save='Common/u_key_service.pas:ConvertToTextFileFmtAdv2', load='Common/u_key_service.pas:ConvertFromTextFileFmtAdv2',
         files='v-Drive active/<startup_file> named in active/state.txt ("startup_file=..."); layer set = qwerty if the '
               'file name contains "qwerty", dvorak if it contains "dvorak" (u_form_main_adv2.pas QWERTY_LAYOUT_TEXT check; '
               'u_file_service.pas LoadStateSettings; new files <name>_qwerty.txt/<name>_dvorak.txt u_form_new.pas)'),
    dict(id='freestyle-edge', app='APPL_FSEDGE', lfm='SmartSetFSEdgePro/u_form_main_fs.lfm',
         form_pas='SmartSetFSEdgePro/u_form_main_fs.pas', key_type='TLabelBox', key_name=r'LabelBox\d+', origin='imgBackdrop',
         images=[('imgBackdrop', 'background')],
         layers=[('top', 'GetTopLayerFSEdge', ''), ('fn', 'GetBotLayerFSEdge', 'fn ')], style='gen1fs',
         save='Common/u_key_service.pas:ConvertToTextFileFmtFS', load='Common/u_key_service.pas:ConvertFromTextFileFmtFS',
         files='v-Drive layouts/layout<N>.txt (startup_file in settings/kbd_settings.txt), lighting/led<N>.txt '
               '(u_file_service.pas LoadStateSettings; u_form_saveas.pas/u_form_load.pas FILE_LAYOUT)'),
    dict(id='freestyle-pro', app='APPL_FSPRO', lfm='SmartSetFSEdgePro/u_form_main_fs.lfm',
         form_pas='SmartSetFSEdgePro/u_form_main_fs.pas', key_type='TLabelBox', key_name=r'LabelBox\d+', origin='imgBackdrop',
         images=[('imgBackdrop', 'background')],
         layers=[('top', 'GetTopLayerFSPro', ''), ('fn', 'GetBotLayerFSPro', 'fn ')], style='gen1fs',
         save='Common/u_key_service.pas:ConvertToTextFileFmtFS', load='Common/u_key_service.pas:ConvertFromTextFileFmtFS',
         files='v-Drive layouts/layout<N>.txt (startup_file in settings/kbd_settings.txt); no lighting files for FS Pro '
               '(lighting UI hidden, u_form_main_fs.pas "Hide Lighting section")'),
    dict(id='freestyle-edge-rgb', app='APPL_RGB', lfm='SmartSetRGB/u_form_main_rgb.lfm',
         form_pas='SmartSetRGB/u_form_main_rgb.pas', key_type='TLabelBox', key_name=r'lbRow\d+_\d+', origin='imgKeyboardLayout',
         images=[('imgKeyboardLayout', 'background'), ('imgKeyboardLighting', 'lighting'),
                 ('imgKeyboardBack', 'lighting_back')],
         layers=[('top', 'GetTopLayerRGB', ''), ('fn', 'GetBotLayerRGB', 'fn ')], style='gen1',
         save='Common/u_key_service.pas:ConvertToTextFileFmt', load='Common/u_key_service.pas:ConvertFromTextFileFmt',
         files='v-Drive layouts/layout<N>.txt, lighting/led<N>.txt; profile from settings/kbd_settings.txt '
               '(u_form_main_rgb.pas GLayoutFilePath+FILE_LAYOUT+profileNumber)'),
    dict(id='tko', app='APPL_TKO', lfm='SmartSetTKO/u_form_main_tko.lfm',
         form_pas='SmartSetTKO/u_form_main_tko.pas', key_type='TLabelBox', key_name=r'lbRow\d+_\d+',
         edge_name=r'lbEdge[LRB]\d+', origin='imgKeyboardLayout',
         images=[('imgKeyboardLayout', 'background'), ('imgKeyboardLighting', 'lighting'),
                 ('imgKeyboardEdge', 'edge'), ('imgKeyboardBack', 'lighting_back'), ('imgEdgeBack', 'edge_back')],
         layers=[('top', 'GetTopLayerTKO', ''), ('fn', 'GetBotLayerTKO', 'fn ')], style='gen1',
         save='Common/u_key_service.pas:ConvertToTextFileFmt', load='Common/u_key_service.pas:ConvertFromTextFileFmt',
         files='v-Drive layouts/layout<N>.txt, lighting/led<N>.txt; profile from settings/kbd_settings.txt '
               '(u_form_main_tko.pas GLayoutFilePath+FILE_LAYOUT+profileNumber)'),
    dict(id='savant-elite2', app='APPL_PEDAL', lfm='SmartSetSavantElite/u_form_keypress.lfm',
         form_pas='SmartSetSavantElite/u_form_keypress.pas', key_type=None, origin='Image1',
         images=[('Image1', 'background')], layers=[], style='pedal',
         save='SmartSetSavantElite/u_key_service_se2.pas:ConvertToTextFileFmtPedal/GetPedalText',
         load='SmartSetSavantElite/u_key_service_se2.pas:ConvertFromTextFileFmt',
         files='v-Drive active/pedals.txt (u_const_pedal.pas GPedalsFile); one line per pedal in order '
               'lpedal mpedal rpedal jack1..jack4 (u_form_keypress.pas ConvertToTextFileFmtPedal calls)'),
]

# SE2 pedals: TPedal ordinal (u_const_pedal.pas) -> configure button, token const.
SE2_PEDALS = [(1, 'bLeft', 'LEFT_PEDAL_TEXT'), (2, 'bMiddle', 'MIDDLE_PEDAL_TEXT'), (3, 'bRight', 'RIGHT_PEDAL_TEXT'),
              (4, 'bJack1', 'JACK1_PEDAL_TEXT'), (5, 'bJack2', 'JACK2_PEDAL_TEXT'), (6, 'bJack3', 'JACK3_PEDAL_TEXT'),
              (7, 'bJack4', 'JACK4_PEDAL_TEXT')]

SYNTAX = {
    'gen2': [
        'layer headers: <base> <keypad> <function1> <function2> <function3> precede each layer '
        '(ConvertToTextFileFmt GetLayerHeader; TEXT_LAYER_* u_const.pas)',
        'remap: [pos]>[action]',
        'tap&hold: [pos]>[tap][t&h<ms>][hold]  (TAP_AND_HOLD=\'t&h\')',
        'multi-modifier: [pos]>[<multimodifiers>]',
        'macro: [{co1}..{co4}]{trigger}>{s<speed>}{x<repeat>}{key}... ; Gen2 macros stored per layer in FMacros '
        '(speed 0..MACRO_SPEED_MAX_RGB, repeat 0..MACRO_FREQ_MAX_RGB; GetTextMacro)',
        'disable: remap to the null action token (see actions.tsv VK_NULL)',
        'unknown/invalid lines kept verbatim per layer (TextLines Keep)'],
    'gen1': [
        'keypad/fn layer: prefix "fn " before the line (KEYPAD_KEY_EDGE); loader detects Pos("fn ",line)<>0',
        'remap: [pos]>[action] ; tap&hold: [pos]>[tap][t&h<ms>][hold] ; multi-modifier: [pos]>[mm]',
        'macro: {co1..co4}{pos}>{s<speed>}{x<repeat>}{keys...}; up to 5 macros per key (Macro1..Macro5, GetTextMacro)',
        'disable: remap to the null action token',
        'unknown/invalid lines kept verbatim per layer'],
    'gen1fs': [
        'keypad/fn layer: prefix "fn " before the line (KEYPAD_KEY_EDGE); loader Pos("fn ",line)<>0',
        'remap: [pos]>[action] ; tap&hold: [pos]>[tap][t&h<ms>][hold]',
        'macro: {co1}{pos}>{s<1..MACRO_SPEED_MAX_FS>}{x<1..MACRO_FREQ_MAX_FS>}{keys...}; up to 3 macros per key '
        '(ConvertToTextFileFmtFS)',
        'disable: remap to the null action token', 'unknown/invalid lines kept verbatim per layer'],
    'adv2': [
        'keypad layer: "kp-" prefix inside the bracket ([kp-pos]) unless the position token is a keypad '
        'exception (KeyPadException: menu play prev next calc kpshft mute vol- vol+ kp0-kp9 numlk kp= kpdiv kpmult '
        'kpmin kpplus kpenter1 kpenter2 kp. kp-insert) which is written bare',
        'remap: [pos]>[action] ; tap&hold: [pos]>[tap][t&h<ms>][hold]',
        'macro: {co1..co3}{pos}>{s<1..MACRO_SPEED_MAX_ADV2>}{keys...}; up to 3 macros per key (ConvertToTextFileFmtAdv2)',
        'disable: remap to the null action token'],
    'pedal': [
        'single action: [lpedal]>[action]',
        'multiple actions: {lpedal}>{-mod}{key}{+mod}... (GetPedalText; ConvertToTextFileFmtPedal)',
        'diff press/release: {-key}{ }{+key} (DIFF_PRESS_REL_TEXT)',
        'non-US keyboard layout (Windows only): action tokens converted to en-US equivalents on save (GetReplacementKey)'],
}


# ------------------------------------------------------------------- helpers

def tsv_escape(v):
    s = str(v)
    return s.replace('\\', '\\\\').replace('\t', '\\t').replace('\n', '\\n').replace('\r', '\\r')


def tsv(rows):
    return ''.join('\t'.join(tsv_escape(c) for c in r) + '\n' for r in rows)


def read(src, rel):
    with open(os.path.join(src, rel), encoding='utf-8', errors='surrogateescape') as f:
        return f.read()


def cite(src, rel, pattern, group=1, nth=0, flags=re.M):
    """Find regex in source file; return (value, 'rel:line')."""
    text = read(src, rel)
    ms = list(re.finditer(pattern, text, flags))
    if len(ms) <= nth:
        raise Fail('pattern %r not found in %s' % (pattern, rel))
    m = ms[nth]
    return m.group(group), '%s:%d' % (rel, text.count('\n', 0, m.start()) + 1)


def color_consts(src):
    text = read(src, 'Common/u_const.pas')
    out = {}
    for m in re.finditer(r'^\s*(KINESIS_\w+)\s*:=\s*RGB\((\d+),\s*(\d+),\s*(\d+)\)', text, re.M):
        out[m.group(1)] = ('#%02X%02X%02X' % tuple(int(x) for x in m.groups()[1:]),
                           'Common/u_const.pas:%d' % (text.count('\n', 0, m.start()) + 1))
    return out


LCL_COLORS = {'clWhite': '#FFFFFF', 'clBlack': '#000000', 'clRed': '#FF0000', 'clNone': 'none', 'clDefault': 'default'}


def lcl_color(v):
    if v is None:
        return ''
    if v in LCL_COLORS:
        return LCL_COLORS[v]
    if re.fullmatch(r'-?\d+|\$[0-9A-Fa-f]+', v):
        n = int(v[1:], 16) if v[0] == '$' else int(v)
        if n < 0 or n > 0xFFFFFF:
            return v
        return '#%02X%02X%02X' % (n & 255, (n >> 8) & 255, (n >> 16) & 255)  # TColor = $00BBGGRR
    return v


def func_lines(src, spec):
    rel, _, funcs = spec.partition(':')
    out = []
    for fn in funcs.split('/'):
        _, where = cite(src, rel, r'^(?:function|procedure)\s+\w+\.(%s)\b' % re.escape(fn))
        out.append('%s (%s)' % (fn, where))
    return ', '.join(out)


def const_cites(src):
    out = []
    for name in ('TAP_AND_HOLD', 'KEYPAD_KEY', 'KEYPAD_KEY_EDGE', 'MACRO_SPEED_TEXT_EDGE', 'MACRO_REPEAT_EDGE',
                 'DIFF_PRESS_REL_TEXT', 'MACRO_SPEED_MAX_ADV2', 'MACRO_SPEED_MAX_FS', 'MACRO_FREQ_MAX_FS',
                 'MACRO_SPEED_MAX_RGB', 'MACRO_FREQ_MAX_RGB', 'MAX_TAP_HOLD'):
        v, where = cite(src, 'Common/u_const.pas', r"^\s*%s\s*=\s*('(?:[^']|'')*'|\d+)\s*;" % name)
        out.append((name, v, where))
    return out


# ------------------------------------------------------------------ extract

def catalog(src, app):
    """Per OS build ConfigKeys list + merged action rows."""
    per_os, rng = {}, None
    for b in OS_BUILDS:
        per_os[b], rng = config_keys(src, app, b)
    return per_os, rng


def first_by_vk(keys):
    d = {}
    for k in keys:
        d.setdefault(k['key'], k)
    return d


def first_by_token(keys):
    d = {}
    for k in keys:
        d.setdefault(k['save'].lower(), k)
    return d


def action_rows(per_os):
    rows = {}
    order = []
    for b in OS_BUILDS:
        keys = per_os[b]
        fvk = first_by_vk(keys)
        ftok = first_by_token(keys)
        for k in keys:
            ident = (str(k['key']), k['save'], k['line'])
            if ident not in rows:
                rows[ident] = dict(k=k, os=[], writes=[], reads=[])
                order.append(ident)
            r = rows[ident]
            r['os'].append(b)
            if fvk[k['key']] is k:
                r['writes'].append(b)
            if ftok[k['save'].lower()] is k:
                r['reads'].append(b)
    out = []
    for ident in order:
        r = rows[ident]
        k = r['k']
        flags = []
        if k['search'] == 'SKIP_SEARCH':
            flags.append('skip_search')
        if k['diff_press_rel']:
            flags.append('diff_press_rel')
        if not k['write_down_up']:
            flags.append('no_down_up')
        if k['modifiers']:
            flags.append('modifiers=' + k['modifiers'])
        label = k['other_display'] or k['display'] or k['value']
        out.append([k['save'], str(k['key']), k['display'] or k['value'], label, k['comment'],
                    ','.join(r['os']), ','.join(r['writes']) or '-', ','.join(r['reads']) or '-',
                    ','.join(flags) or '-', 'Common/u_const.pas:%d' % k['line']])
    return out


def resolve_token(keys_os, tok):
    k = first_by_token(keys_os).get(tok.lower())
    return k['key'] if k else None


def extract_family(fam, src, commit):
    files = {}
    root = parse_lfm(os.path.join(src, fam['lfm']))
    per_os, rng = catalog(src, fam['app'])
    mac, win = per_os['mac'], per_os['win']

    # images
    origin = None
    img_meta = []
    if fam['origin']:
        o = find(root, fam['origin'])
        origin = abspos(o)
    for objname, base in fam['images']:
        o = find(root, objname)
        pic = picture(o, fam['lfm'])
        fn = '%s.%s' % (base, pic['ext'])
        files[fn] = pic['data']
        x, y = abspos(o)
        img_meta.append((fn, pic, o, x - origin[0], y - origin[1]))

    # layers
    layers, layer_edges = [], []
    for lname, func, prefix in fam['layers']:
        kb, edges, fline = layer_builder(src, func)
        layers.append((lname, func, prefix, kb, fline))
        layer_edges.append((lname, edges))

    def tok_for(vk, keys):
        k = first_by_vk(keys).get(Sym(vk))
        return k['save'] if k else None

    # widgets
    widgets, edge_widgets, ignored = [], [], []
    if fam['key_type']:
        for o in walk(root):
            if o.typ == fam['key_type'] and 'Index' in o.props:
                if re.fullmatch(fam['key_name'], o.name):
                    widgets.append(o)
                elif fam.get('edge_name') and re.fullmatch(fam['edge_name'], o.name):
                    edge_widgets.append(o)
                else:
                    ignored.append(o)
    else:
        for idx, name, const in SE2_PEDALS:
            o = find(root, name)
            o.props.setdefault('Index', (str(idx), o.line))
            widgets.append(o)
    if origin is None:  # Adv2: no keyboard bitmap; use the innermost panel containing all keys
        chains = []
        for w in widgets:
            c, p = [], w.parent
            while p is not None:
                c.append(p)
                p = p.parent
            chains.append(c[::-1])
        common = None
        for objs in zip(*chains):
            if all(x is objs[0] for x in objs):
                common = objs[0]
            else:
                break
        origin = abspos(common)
        fam['origin_obj'] = common
    else:
        fam['origin_obj'] = find(root, fam['origin'])

    problems = []
    key_rows = []
    pos_rows = []
    pedal_tokens = {}
    if fam['style'] == 'pedal':
        for idx, name, const in SE2_PEDALS:
            v, where = cite(src, 'SmartSetSavantElite/u_const_pedal.pas', r"^\s*%s\s*=\s*'([^']*)'" % const)
            pedal_tokens[idx] = (v, where)

    for w in sorted(widgets, key=lambda o: (int(o.get('Index')), o.name)):
        idx = int(w.get('Index'))
        x, y = abspos(w)
        rx, ry = x - origin[0], y - origin[1]
        vis = w.get('Visible', 'True')
        row = [idx, w.name, rx, ry, w.int('Width'), w.int('Height'), vis]
        if fam['style'] == 'pedal':
            tok, where = pedal_tokens[idx]
            row += [tok, 'DATA NOT AVAILABLE', where]
        else:
            # position token is the first layer's PositionKey.SaveValue (same physical key on all layers)
            per_layer = []
            postok = None
            for lname, func, prefix, kb, fline in layers:
                k = next((k for k in kb if k['idx'] == idx), None)
                if k is None:
                    per_layer += ['-', '-']
                    continue
                t_mac, t_win = tok_for(k['pos'], mac), tok_for(k['pos'], win)
                if t_mac != t_win:
                    problems.append('%s idx %d layer %s: position token differs mac=%s win=%s' %
                                    (fam['id'], idx, lname, t_mac, t_win))
                if postok is None:
                    postok = t_mac
                a = tok_for(k['orig'], mac)
                per_layer.append(('(none)' if t_mac == '' else t_mac) if t_mac is not None else 'UNMAPPED(%s)' % k['pos'])
                per_layer.append(('(none)' if a == '' else a) if a is not None else 'UNMAPPED(%s)' % k['orig'])
                if t_mac is None:
                    problems.append('%s idx %d: %s has no ConfigKeys entry (u_key_service.pas:%d)' %
                                    (fam['id'], idx, k['pos'], k['line']))
            if postok is None:
                problems.append('%s widget %s Index %d has no KBKey in any layer (%s:%d)' %
                                (fam['id'], w.name, idx, fam['lfm'], w.line))
            row += [postok or ('(none)' if postok == '' else '-')] + per_layer + ['%s:%d' % (fam['lfm'], w.line)]
        key_rows.append(row)

    # positions.tsv rows (from layer builders, independent of widgets)
    widget_by_idx = {}
    for w in widgets:
        widget_by_idx.setdefault(int(w.get('Index')), w.name)
    kp_exc = None
    if fam['style'] == 'adv2':
        body, _ = cite(src, 'Common/u_key_service.pas', r'function TKeyService\.KeyPadException[^;]*;(.*?)\nend;', 1, flags=re.S)
        kp_exc = set(re.findall(r"value = '([^']*)'", body))
        gkpe, _ = cite(src, 'Common/u_key_service.pas', r'function TKeyService\.GetKeyPadException[^;]*;(.*?)\nend;', 1, flags=re.S)
        kp_map = dict(re.findall(r"'([^']*)':\s*result\s*:=\s*(VK_\w+)", gkpe))
    for lname, func, prefix, kb, fline in layers:
        for k in kb:
            raw = tok_for(k['pos'], mac)
            if not raw:
                # '' = hardware key with an empty SaveValue (Adv2 Program/Keypad): never written
                written, rt = '-', ('n/a(empty token, not editable)' if raw == '' else 'no')
            elif fam['style'] == 'adv2':
                bare = (prefix == '') or raw in kp_exc
                written = '[%s]' % (raw if bare else prefix + raw)
                # loader: strip kp-, GetKeyPadException first, else FindKeyConfig(token)
                vk = Sym(kp_map[raw]) if raw in kp_map else resolve_token(mac, raw)
                rt = 'yes' if vk == Sym(k['pos']) else 'no(resolves to %s)' % vk
            else:
                # gen2: prefix is the layer header line (<base> ...), not part of the line
                written = '[%s]' % raw if fam['style'] == 'gen2' else '%s[%s]' % (prefix, raw)
                vk = resolve_token(mac, raw)
                rt = 'yes' if vk == Sym(k['pos']) else 'no(resolves to %s)' % vk
            if rt != 'yes' and k['can_edit']:
                problems.append('%s layer %s idx %d: written position %s does not round-trip on load: %s' %
                                (fam['id'], lname, k['idx'], written, rt))
            dflt = tok_for(k['orig'], mac)
            dflt = ('(none)' if dflt == '' else dflt) if dflt is not None else 'UNMAPPED(%s)' % k['orig']
            pos_rows.append([lname, prefix or '-', k['idx'], raw or ('(none)' if raw == '' else '-'), written, k['pos'], dflt, k['orig'],
                             'yes' if k['can_edit'] else 'no', 'yes' if k['can_macro'] else 'no', rt,
                             widget_by_idx.get(k['idx'], '-'), 'Common/u_key_service.pas:%d' % k['line']])
    if fam['style'] == 'pedal':
        for idx, name, const in SE2_PEDALS:
            tok, where = pedal_tokens[idx]
            pos_rows.append(['pedals', '-', idx, tok, '[%s]>[..] or {%s}>{..}' % (tok, tok), const, 'DATA NOT AVAILABLE',
                             '-', 'yes', 'yes', 'yes', name, where])

    seen = {}
    for w in widgets:
        i = int(w.get('Index'))
        if i in seen:
            problems.append('%s: widgets %s and %s share Index %d' % (fam['id'], seen[i], w.name, i))
        seen[i] = w.name
    for lname, func, prefix, kb, fline in layers:
        idxs = [k['idx'] for k in kb]
        if len(set(idxs)) != len(idxs):
            problems.append('%s layer %s has duplicate indexes' % (fam['id'], lname))
    # layer keys without widget
    for lname, func, prefix, kb, fline in layers:
        for k in kb:
            if k['idx'] not in widget_by_idx:
                problems.append('%s layer %s idx %d (%s) has no on-screen widget' % (fam['id'], lname, k['idx'], k['pos']))

    for o in ignored:
        problems.append('%s: ignored %s %s (Index=%s, Visible=%s) not a key widget (%s:%d)' % (
            fam['id'], o.typ, o.name, o.get('Index'), o.get('Visible', 'True'), fam['lfm'], o.line))
    edge_rows = []
    for w in sorted(edge_widgets, key=lambda o: (int(o.get('Index')), o.name)):
        idx = int(w.get('Index'))
        x, y = abspos(w)
        row = [idx, w.name, x - origin[0], y - origin[1], w.int('Width'), w.int('Height'), w.get('Visible', 'True')]
        for lname, edges in layer_edges:
            e = next((e for e in edges if e['idx'] == idx), None)
            row.append((tok_for(e['orig'], mac) or 'UNMAPPED(%s)' % e['orig']) if e else '-')
            if e is None:
                problems.append('%s edge widget %s Index %d not in %s EdgeKeyList' % (fam['id'], w.name, idx, lname))
        row.append('%s:%d' % (fam['lfm'], w.line))
        edge_rows.append(row)

    hdr = ['# Derived from KinesisCorporation/SmartSetApps (GPL-3.0), commit %s' % commit,
           '# Generated by scripts/extract_smartset_ui.py; do not edit by hand.',
           '# family=%s GApplication=%s form=%s' % (fam['id'], fam['app'], fam['lfm'])]

    layer_cols = [c % l[0] for l in layers for c in ('pos_%s', 'default_%s')]
    kh = hdr + [
        '# geometry: x,y,w,h in pixels relative to the top-left of %s (%s)' % (
            fam['origin_obj'].name, 'background image' if fam['origin'] else 'innermost panel holding all keys; no bitmap'),
        '# index = widget Index property = TKBKey index (GetKbKeyByIndex). visible = LFM Visible (default True).',
        '# position_token = first layer PositionKey.SaveValue (mac build ConfigKeys; win build identical, checked).',
        '# pos_<layer> = position token on that layer (gen1 fn / Adv2 keypad / Adv2 dvorak layers address keys by '
        'their own layer identity); written form incl. "fn "/"kp-"/headers in positions.tsv.',
        '# default_<layer> = OriginalKey.SaveValue of that layer builder (%s).' % ', '.join(
            '%s=%s' % (l[0], l[1]) for l in layers) if layers else '# default actions: DATA NOT AVAILABLE (pedal defaults not in app source).',
        '\t'.join(['index', 'widget_name', 'x', 'y', 'w', 'h', 'visible', 'position_token'] + layer_cols + ['source'])]
    files['keys.tsv'] = ('\n'.join(kh) + '\n' + tsv(key_rows)).encode()

    ph = hdr + ['# file: ' + fam['files'],
                '# save: %s ; load: %s' % (func_lines(src, fam['save']), func_lines(src, fam['load'])),
                '# constants: ' + ' '.join('%s=%s (%s)' % c for c in const_cites(src)),
                ('# disable key = remap to VK_NULL (SetModifiedKey(VK_NULL ...) in %s)' %
                 cite(src, fam['form_pas'], r'SetModifiedKey\((VK_NULL)')[1]) if fam['style'] != 'pedal' else
                '# disable: no VK_NULL path in the SE2 form; a pedal with no keys is written as "[lpedal]>" '
                '(empty PedalText, ConvertToTextFileFmtPedal/GetPedalText)'] + \
        ['# syntax: ' + s for s in SYNTAX[fam['style']]] + [
        '# written = how the position appears on the left of ">" for that layer; roundtrip = loader maps it back '
        'to the same key (FindKeyConfig(token) first-match, then GetPositionKBKey).',
        '# layer_marker: gen2 = header line opening the layer; FS/RGB/TKO = "fn " line prefix; Adv2 = "kp-" token prefix.',
        '\t'.join(['layer', 'layer_marker', 'index', 'token', 'written', 'position_vk', 'default_action', 'default_vk', 'can_edit',
                   'can_macro', 'roundtrip', 'widget', 'source'])]
    if edge_rows:
        eh = hdr + ['# edge lighting zones (TLabelBox lbEdge*): index = EdgeKeyList index (GetEdgeKeyByIndex); '
                    'geometry relative to %s; token = edge zone SaveValue per layer (lighting files only).' % fam['origin_obj'].name,
                    '\t'.join(['index', 'widget_name', 'x', 'y', 'w', 'h', 'visible'] +
                              ['token_%s' % l for l, _ in layer_edges] + ['source'])]
        files['edges.tsv'] = ('\n'.join(eh) + '\n' + tsv(edge_rows)).encode()
    files['positions.tsv'] = ('\n'.join(ph) + '\n' + tsv(pos_rows)).encode()

    arows = action_rows(per_os)
    ah = hdr + ['# ConfigKeys catalog from GetConfigKeys (Common/u_const.pas:%d-%d) evaluated with GApplication=%s for '
                'each OS build ({$ifdef Win32}=win, {$ifdef Darwin}=mac, linux=neither; no official Linux build).' %
                (rng[0], rng[1], fam['app']),
                '# token = SaveValue written to files. writes = builds where this entry is the first for its VK '
                '(GetKeyConfig -> what the app writes); reads = builds where it is the first for its token '
                '(FindKeyConfig(string) -> what a token loads as). "-" = shadowed.',
                '# The UI menus may expose only a subset; this is every token the key service knows for the family.',
                '\t'.join(['token', 'vk', 'display', 'label', 'group', 'os', 'writes', 'reads', 'flags', 'source'])]
    files['actions.tsv'] = ('\n'.join(ah) + '\n' + tsv(arows)).encode()

    files['meta.tsv'] = meta(fam, src, commit, root, img_meta, widgets, hdr).encode()
    stats = dict(keys=len(key_rows), edges=len(edge_rows), positions=len(pos_rows), actions=len(arows),
                 images=[(fn, p['w'], p['h'], len(p['data'])) for fn, p, o, x, y in img_meta],
                 tokens=[r[7] for r in key_rows])
    return files, problems, stats


def meta(fam, src, commit, root, img_meta, widgets, hdr):
    rows = []
    oo = fam['origin_obj']
    ox, oy = abspos(oo)
    rows.append(['form', root.name, '%dx%d' % (root.int('Width'), root.int('Height')), '%s:%d' % (fam['lfm'], root.line)])
    rows.append(['form_font', '%s height=%s color=%s' % (lfm_str(root.get('Font.Name')), root.get('Font.Height', ''),
                                                          lcl_color(root.get('Font.Color'))), '', '%s:%d' % (fam['lfm'], root.line)])
    rows.append(['origin', oo.name, 'form_xy=%d,%d size=%dx%d' % (ox, oy, oo.int('Width'), oo.int('Height')),
                 '%s:%d' % (fam['lfm'], oo.line)])
    for fn, p, o, x, y in img_meta:
        props = ' '.join('%s=%s' % (k, v[0]) for k, v in sorted(o.props.items())
                         if k not in ('Picture.Data', 'Left', 'Top', 'Width', 'Height', 'Hint')
                         and not k.startswith('On') and isinstance(v[0], str))
        rows.append(['image', fn, '%dx%d %s %d bytes; widget %s %dx%d at %d,%d rel origin; %s' % (
            p['w'], p['h'], p['cls'], len(p['data']), o.name, o.int('Width'), o.int('Height'), x, y,
            props or '(LCL defaults: Stretch=False Center=False Proportional=False -> drawn at 0,0 and clipped)'),
            '%s:%d' % (fam['lfm'], p['line'])])
        rows.append(['image_markings', fn, MARKINGS.get((fam['id'], fn), 'none observed'), 'visual review'])
    # key widget style: most common values
    for prop in ('Font.Name', 'Font.Height', 'Font.Style', 'Font.Color', 'BorderColor', 'BackColor', 'NextColor',
                 'CornerSize', 'BorderWidth', 'BorderStyle', 'Color', 'Alignment', 'Layout'):
        vals = {}
        for w in widgets:
            v = w.get(prop)
            if v is not None:
                vals[v] = vals.get(v, 0) + 1
        if vals:
            desc = ' '.join('%s(x%d)' % (lfm_str(v) if v.startswith("'") else
                                         (lcl_color(v) if 'Color' in prop else v), n)
                            for v, n in sorted(vals.items(), key=lambda kv: (-kv[1], kv[0])))
            rows.append(['key_' + prop.replace('.', '_').lower(), desc, 'lfm', fam['lfm']])
    colors = color_consts(src)
    for name in sorted(colors):
        rows.append(['color', name, colors[name][0], colors[name][1]])
    for k, v, w in runtime_meta(fam, src):
        rows.append(['runtime', k, v, w])
    mh = hdr + ['# kind\tkey\tvalue\tsource   (colors as #RRGGBB; LCL TColor $00BBGGRR converted)']
    return '\n'.join(mh) + '\n' + tsv(rows)


# Visual review (2026-12): product renderings that carry incidental trademark markings. Separate
# logo assets (imgLogo*, imgKinesis*, imgSmartSet*, Images/*Logo*) are never extracted.
MARKINGS = {
    ('freestyle-edge-rgb', 'background.png'): 'KinesisGaming wordmark printed top-left of the case rendering',
    ('freestyle-edge-rgb', 'lighting.png'): 'KinesisGaming wordmark printed top-left of the case rendering',
    ('tko', 'background.png'): 'faint mirrored KinesisGaming wordmark on the top edge of the case rendering',
    ('tko', 'lighting.png'): 'faint mirrored KinesisGaming wordmark on the top edge of the case rendering',
    ('savant-elite2', 'background.jpg'): 'device label text "Savant Elite2" / "KINESIS CORPORATION" in the diagram',
}

RUNTIME = {
    'adv360': [('active_color (remapped key text)', r'^\s*activeColor\s*:=\s*(\w+);'),
               ('selected_key_color', r'^\s*selKeyColor\s*:=\s*(\w+);'),
               ('default_key_font_size', r'^\s*defaultKeyFontSize\s*:=\s*(\d+);'),
               ('key_text_color (unmodified)', r'keyButton\.Font\.Color\s*:=\s*(clWhite);'),
               ('key_corner_size', r'keyButton\.CornerSize\s*:=\s*(\d+);'),
               ('runtime_override_image', r"(backgroundlayout\.png)")],
    'freestyle-edge': [('accent_color FS Edge', r'^\s*blueColor\s*:=\s*(KINESIS_BLUE_EDGE);'),
                       ('default_key_font', r"^\s*defaultKeyFontName\s*:=\s*'([^']*)';"),
                       ('default_key_font_size', r'^\s*defaultKeyFontSize\s*:=\s*(\d+);'),
                       ('selected_key_border_width', r'keyButton\.BorderWidth\s*:=\s*(3);'),
                       ('selected_key_border_color', r'keyButton\.BorderColor\s*:=\s*(blueColor);')],
    'freestyle-pro': [('accent_color FS Pro', r'^\s*blueColor\s*:=\s*(KINESIS_BLUE);'),
                      ('pro_hides_lighting', r'//(Hide Lighting section)'),
                      ('default_key_font', r"^\s*defaultKeyFontName\s*:=\s*'([^']*)';"),
                      ('default_key_font_size', r'^\s*defaultKeyFontSize\s*:=\s*(\d+);'),
                      ('selected_key_border_width', r'keyButton\.BorderWidth\s*:=\s*(3);')],
    'freestyle-edge-rgb': [('active_color', r'^\s*activeColor\s*:=\s*(\w+);'),
                           ('default_key_font (win)', r"^\s*defaultKeyFontName\s*:=\s*'([^']*)';"),
                           ('default_key_font_size (win)', r'^\s*defaultKeyFontSize\s*:=\s*(\d+);'),
                           ('selected_key_border_width', r'keyButton\.BorderWidth\s*:=\s*(3);'),
                           ('layout_vs_lighting_image_swap', r'(imgKeyboardLighting\.Visible\s*:=\s*true)')],
    'tko': [('active_color', r'^\s*activeColor\s*:=\s*(\w+);'),
            ('default_key_font_size', r'^\s*defaultKeyFontSize\s*:=\s*(\d+);'),
            ('selected_key_border_width', r'keyButton\.BorderWidth\s*:=\s*(3);'),
            ('edge_image_swap', r'(imgKeyboardEdge\.Visible\s*:=\s*true)'),
            ('runtime_override_images', r"(backgroundlayout\.png)")],
    'advantage2': [('accent_color', r'^\s*blueColor\s*:=\s*(KINESIS_BLUE);'),
                   ('default_key_font', r"^\s*defaultKeyFontName\s*:=\s*'([^']*)';"),
                   ('default_key_font_size', r'^\s*defaultKeyFontSize\s*:=\s*(\d+);'),
                   ('selected_key_border_width', r'pnlButton\.BorderWidth\s*:=\s*(2);')],
    'savant-elite2': [],
}


def runtime_meta(fam, src):
    out = []
    for key, pat in RUNTIME[fam['id']]:
        v, where = cite(src, fam['form_pas'], pat)
        out.append((key, v, where))
    return out


# --------------------------------------------------------------------- main

def adv360_positions():
    p = os.path.join(ROOT, 'data', 'adv360', 'positions.tsv')
    with open(p, encoding='utf-8') as f:
        return {l.split('\t')[0] for l in f if l.strip() and not l.startswith('#')}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--src', default=os.path.join(ROOT, 'SmartSetApps'))
    ap.add_argument('--out', default=os.path.join(ROOT, 'data', 'ui'))
    ap.add_argument('--check', action='store_true')
    a = ap.parse_args()
    try:
        commit = subprocess.run(['git', '-C', a.src, 'rev-parse', 'HEAD'], check=True,
                                capture_output=True, text=True).stdout.strip()
    except (OSError, subprocess.CalledProcessError) as e:
        print('cannot read SmartSetApps commit: %s' % e, file=sys.stderr)
        return 2
    outputs, all_problems = {}, []
    try:
        for fam in FAMILIES:
            files, problems, st = extract_family(fam, a.src, commit)
            for fn, data in files.items():
                outputs[os.path.join(fam['id'], fn)] = data
            all_problems += problems
            imgs = ', '.join('%s %dx%d (%d B)' % i for i in st['images']) or 'none (no keyboard bitmap)'
            print('%-19s keys=%-3d edges=%-2d positions=%-3d actions=%-4d images: %s' % (
                fam['id'], st['keys'], st['edges'], st['positions'], st['actions'], imgs))
            if fam['id'] == 'adv360':
                known = adv360_positions()
                toks = [t for t in st['tokens'] if t != '-']
                miss = sorted(set(toks) - known)
                extra = sorted(known - set(toks))
                print('  adv360 tokens vs data/adv360/positions.tsv: %d emitted, missing-from-catalog=%s, '
                      'catalog-not-on-screen=%s' % (len(toks), miss or 'none', extra or 'none'))
                if miss:
                    all_problems.append('adv360 tokens not in data/adv360/positions.tsv: %s' % ' '.join(miss))
    except Fail as e:
        print('extract failed: %s' % e, file=sys.stderr)
        return 2
    for p in all_problems:
        print('  note: ' + p)
    if a.check:
        bad = []
        for rel, data in sorted(outputs.items()):
            path = os.path.join(a.out, rel)
            try:
                with open(path, 'rb') as f:
                    if f.read() != data:
                        bad.append('differs: ' + rel)
            except OSError:
                bad.append('missing: ' + rel)
        for d in sorted(os.listdir(a.out)) if os.path.isdir(a.out) else []:
            for fn in sorted(os.listdir(os.path.join(a.out, d))) if os.path.isdir(os.path.join(a.out, d)) else []:
                if os.path.join(d, fn) not in outputs:
                    bad.append('stale: ' + os.path.join(d, fn))
        for b in bad:
            print(b, file=sys.stderr)
        print('check: %s' % ('FAIL' if bad else 'ok'))
        return 1 if bad else 0
    for rel, data in sorted(outputs.items()):
        path = os.path.join(a.out, rel)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        try:
            with open(path, 'rb') as f:
                if f.read() == data:
                    continue
        except OSError:
            pass
        tmp = path + '.tmp'
        with open(tmp, 'wb') as f:
            f.write(data)
        os.replace(tmp, path)
    print('wrote %d files under %s' % (len(outputs), a.out))
    return 0


if __name__ == '__main__':
    sys.exit(main())

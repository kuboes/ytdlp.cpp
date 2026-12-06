#!/usr/bin/env python3
"""Generate src/options_table.hpp from yt_dlp/options.py by AST analysis.

Reads ../yt-dlp-src/yt_dlp/options.py (never imports yt_dlp), extracts every
add_option() call inside create_parser() (including the two loops that expand
the deprecated_* lists), evaluates the keyword arguments with a small
whitelisted AST evaluator, and emits a C++ table of OptionDef structs.

Constants that options.py pulls from other modules (version, update,
postprocessor ext lists, SponsorBlock categories, ...) are copied here as
plain values -- see the NS namespace below. They were verified against the
originals in yt-dlp-src; if upstream changes them, update the values here
and re-run.

Usage: python3 scripts/gen_options_table.py
Output: src/options_table.hpp (generated -- do not edit by hand).
"""
import ast
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CPP_DIR = os.path.dirname(HERE)
SRC = os.path.join(CPP_DIR, '..', 'yt-dlp-src', 'yt_dlp', 'options.py')
OUT = os.path.join(CPP_DIR, 'src', 'options_table.hpp')

# ---------------------------------------------------------------------------
# Values copied from the original modules (verified against yt-dlp-src).
# ---------------------------------------------------------------------------
CHANNEL = 'stable'
VERSION = '2026.12.06'
UPDATE_SOURCES = {
    'stable': 'yt-dlp/yt-dlp',
    'nightly': 'yt-dlp/yt-dlp-nightly-builds',
    'master': 'yt-dlp/yt-dlp-master-builds',
}
POSTPROCESS_WHEN = ('pre_process', 'after_filter', 'video', 'before_dl',
                    'post_process', 'after_move', 'after_video', 'playlist')
OUTTMPL_TYPES = {
    'chapter': None, 'subtitle': None, 'thumbnail': None,
    'description': 'description', 'annotation': 'annotations.xml',
    'infojson': 'info.json', 'link': None, 'pl_video': None,
    'pl_thumbnail': None, 'pl_description': 'description',
    'pl_infojson': 'info.json',
}
SUPPORTED_BROWSERS = {'brave', 'chrome', 'chromium', 'edge', 'opera',
                      'vivaldi', 'whale', 'firefox', 'safari'}
SUPPORTED_KEYRINGS = {'KWALLET', 'KWALLET5', 'KWALLET6', 'GNOMEKEYRING',
                      'BASICTEXT'}
# downloader/external.py: classes ending in FD minus ExternalFD/FragmentFD,
# get_basename() == class name minus 'FD', lowercased; HttpieFD.EXE_NAME='http'
EXTERNAL_DOWNLOADERS = ['aria2c', 'axel', 'curl', 'ffmpeg', 'httpie', 'wget']
# postprocessor/ffmpeg.py + utils/_utils.py MEDIA_EXTENSIONS
COMMON_VIDEO = ('avi', 'flv', 'mkv', 'mov', 'mp4', 'webm')
COMMON_AUDIO = ('aiff', 'alac', 'flac', 'm4a', 'mka', 'mp3', 'ogg', 'opus', 'wav')
ACODECS = ('mp3', 'aac', 'm4a', 'opus', 'vorbis', 'flac', 'alac', 'wav')
SUBTITLE_EXTS = ('srt', 'vtt', 'ass', 'lrc')
THUMBNAIL_EXTS = ('jpg', 'png', 'webp')
# FFmpegVideoRemuxerPP inherits FFmpegVideoConvertorPP.SUPPORTED_EXTS
REMUX_EXTS = tuple(sorted((*COMMON_VIDEO, 'gif'))) + tuple(sorted((*COMMON_AUDIO, 'aac', 'vorbis')))
SB_CATEGORIES = {
    'sponsor': 'Sponsor', 'intro': 'Intermission/Intro Animation',
    'outro': 'Endcards/Credits', 'selfpromo': 'Unpaid/Self Promotion',
    'preview': 'Preview/Recap', 'filler': 'Filler Tangent',
    'interaction': 'Interaction Reminder',
    'music_offtopic': 'Non-Music Section', 'hook': 'Hook/Greetings',
    'poi_highlight': 'Highlight', 'chapter': 'Chapter',
}
SB_NON_SKIPPABLE = {'poi_highlight': 'Highlight', 'chapter': 'Chapter'}
DEFAULT_SB_CHAPTER_TITLE = '[SponsorBlock]: %(category_names)l'
ALIAS_TRIGGER_LIMIT = 100
# update.py: detect_variant() == 'unknown' in this checkout (no .git next to
# update.py when run from here), so is_non_updateable() is the 'unknown' text.
NON_UPDATEABLE_UNKNOWN = ('You installed yt-dlp from a manual build or with '
                          'a package manager; Use that to update')
COMPAT_ALLOWED = {
    'filename', 'filename-sanitization', 'format-sort', 'abort-on-error',
    'format-spec', 'no-playlist-metafiles', 'multistreams', 'no-live-chat',
    'playlist-index', 'list-formats', 'no-direct-merge',
    'playlist-match-filter', 'no-attach-info-json',
    'embed-thumbnail-atomicparsley', 'no-external-downloader-progress',
    'embed-metadata', 'seperate-video-versions', 'no-clean-infojson',
    'no-keep-subs', 'no-certifi', 'no-youtube-channel-redirect',
    'no-youtube-unavailable-videos', 'no-youtube-prefer-utc-upload-date',
    'prefer-legacy-http-handler', 'manifest-filesize-approx',
    'allow-unsafe-ext', 'prefer-vp9-sort', 'mtime-by-default',
    'allow-unsafe-exec-expansion',
}
COMPAT_ALIASES = {
    'youtube-dl': ['all', '-multistreams', '-playlist-match-filter',
                   '-manifest-filesize-approx', '-allow-unsafe-ext',
                   '-prefer-vp9-sort', '-allow-unsafe-exec-expansion'],
    'youtube-dlc': ['all', '-no-youtube-channel-redirect', '-no-live-chat',
                    '-playlist-match-filter', '-manifest-filesize-approx',
                    '-allow-unsafe-ext', '-prefer-vp9-sort',
                    '-allow-unsafe-exec-expansion'],
    '2021': ['2022', 'no-certifi', 'filename-sanitization'],
    '2022': ['2023', 'no-external-downloader-progress',
             'playlist-match-filter', 'prefer-legacy-http-handler',
             'manifest-filesize-approx'],
    '2023': ['2024', 'prefer-vp9-sort'],
    '2024': ['2025', 'mtime-by-default'],
    '2025': [],
}
SUPPRESS = 'SUPPRESSHELP'


class _ClassNS(dict):
    """Attribute access on a plain dict (FFmpegMergerPP.SUPPORTED_EXTS)."""


def _ns():
    return {
        'CHANNEL': CHANNEL,
        'UPDATE_SOURCES': UPDATE_SOURCES,
        'POSTPROCESS_WHEN': POSTPROCESS_WHEN,
        'OUTTMPL_TYPES': OUTTMPL_TYPES,
        'SUPPORTED_BROWSERS': SUPPORTED_BROWSERS,
        'SUPPORTED_KEYRINGS': SUPPORTED_KEYRINGS,
        'DEFAULT_SPONSORBLOCK_CHAPTER_TITLE': DEFAULT_SB_CHAPTER_TITLE,
        'FFmpegMergerPP': _ClassNS(SUPPORTED_EXTS=COMMON_VIDEO),
        'FFmpegExtractAudioPP': _ClassNS(SUPPORTED_EXTS=tuple(ACODECS)),
        'FFmpegVideoRemuxerPP': _ClassNS(SUPPORTED_EXTS=REMUX_EXTS),
        'FFmpegSubtitlesConvertorPP': _ClassNS(SUPPORTED_EXTS=SUBTITLE_EXTS),
        'FFmpegThumbnailsConvertorPP': _ClassNS(SUPPORTED_EXTS=THUMBNAIL_EXTS),
        'SponsorBlockPP': _ClassNS(CATEGORIES=SB_CATEGORIES,
                                   NON_SKIPPABLE_CATEGORIES=SB_NON_SKIPPABLE),
        '_YoutubeDLOptionParser': _ClassNS(ALIAS_TRIGGER_LIMIT=ALIAS_TRIGGER_LIMIT),
        '_PRESET_ALIASES': {
            'mp3': ['-f', 'ba[acodec^=mp3]/ba/b', '-x', '--audio-format', 'mp3'],
            'aac': ['-f', 'ba[acodec^=aac]/ba[acodec^=mp4a.40.]/ba/b', '-x', '--audio-format', 'aac'],
            'mp4': ['--merge-output-format', 'mp4', '--remux-video', 'mp4', '-S',
                    'vcodec:h264,lang,quality,res,fps,hdr:12,acodec:aac'],
            'mkv': ['--merge-output-format', 'mkv', '--remux-video', 'mkv'],
            'sleep': ['--sleep-subtitles', '5', '--sleep-requests', '0.75',
                      '--sleep-interval', '10', '--max-sleep-interval', '20'],
        },
    }


NS = _ns()


def _format_field(obj, field=None, template='%s', default='', func=lambda x: x):
    # utils.format_field simplified: field is always None in options.py uses.
    val = obj if field is None else None
    if not val:
        return default
    return template % func(val)


def _ev(node):
    """Evaluate an AST expression node against NS. Raises on unknown forms."""
    if not isinstance(node, ast.AST):
        # already-evaluated value (e.g. from **when_prefix expansion)
        return node
    if isinstance(node, ast.Constant):
        return node.value
    if isinstance(node, ast.Name):
        if node.id in NS:
            return NS[node.id]
        if node.id in ('True', 'False', 'None'):
            return {'True': True, 'False': False, 'None': None}[node.id]
        raise ValueError(f'unknown name {node.id!r}')
    if isinstance(node, ast.List):
        return [_ev(e) for e in node.elts]
    if isinstance(node, ast.Tuple):
        return tuple(_ev(e) for e in node.elts)
    if isinstance(node, ast.Set):
        return {_ev(e) for e in node.elts}
    if isinstance(node, ast.Dict):
        return {_ev(k): _ev(v) for k, v in zip(node.keys, node.values)}
    if isinstance(node, ast.UnaryOp) and isinstance(node.op, ast.USub):
        return -_ev(node.operand)
    if isinstance(node, ast.UnaryOp) and isinstance(node.op, ast.Not):
        return not _ev(node.operand)
    if isinstance(node, ast.BinOp) and isinstance(node.op, ast.Add):
        return _ev(node.left) + _ev(node.right)
    if isinstance(node, ast.BinOp) and isinstance(node.op, ast.Sub):
        return _ev(node.left) - _ev(node.right)
    if isinstance(node, ast.JoinedStr):
        out = []
        for v in node.values:
            if isinstance(v, ast.Constant):
                out.append(str(v.value))
            elif isinstance(v, ast.FormattedValue):
                if v.format_spec is not None:
                    raise ValueError('f-string with format_spec unsupported')
                out.append(str(_ev(v.value)))
            else:
                raise ValueError(f'unsupported JoinedStr part {v!r}')
        return ''.join(out)
    if isinstance(node, ast.Attribute):
        if isinstance(node.value, ast.Name) and node.value.id == 'optparse':
            if node.attr == 'SUPPRESS_HELP':
                return SUPPRESS
            raise ValueError(f'unsupported optparse.{node.attr}')
        base = _ev(node.value)
        if isinstance(base, dict):
            return base[node.attr]
        return getattr(base, node.attr)
    if isinstance(node, ast.Subscript):
        val = _ev(node.value)
        return val[_ev(node.slice)]
    if isinstance(node, ast.Call):
        return _ev_call(node)
    if isinstance(node, ast.Lambda):
        return ('__lambda__', ast.unparse(node))
    if isinstance(node, ast.Starred):
        raise ValueError('Starred not evaluatable here')
    raise ValueError(f'unsupported AST node {ast.dump(node)[:120]}')


def _ev_call(node):
    f = node.func
    # module-level helpers
    if isinstance(f, ast.Name):
        if f.id == 'format_field':
            args = [_ev(a) for a in node.args]
            kw = {k.arg: _ev(k.value) for k in node.keywords}
            return _format_field(*args, **kw)
        if f.id == 'is_non_updateable':
            return NON_UPDATEABLE_UNKNOWN
        if f.id == 'list_external_downloaders':
            return list(EXTERNAL_DOWNLOADERS)
        if f.id == 'sorted':
            return sorted(_ev(node.args[0]))
        if f.id == 'list':
            return list(_ev(node.args[0])) if node.args else []
        if f.id == 'set':
            return set(_ev(node.args[0])) if node.args else set()
        if f.id == 'map':
            fn, it = node.args[0], _ev(node.args[1])
            if isinstance(fn, ast.Attribute) and fn.attr == 'escape':
                return [re.escape(x) for x in it]
            if isinstance(fn, ast.Attribute) and fn.attr == 'lower':
                return [str.lower(x) for x in it]
            raise ValueError(f'unsupported map fn {ast.unparse(fn)}')
        if f.id == 're':
            raise ValueError('bare re call unsupported')
        raise ValueError(f'unsupported call to {f.id}')
    if isinstance(f, ast.Attribute):
        base = _ev(f.value)
        if f.attr == 'join' and isinstance(base, str):
            return base.join(_ev(node.args[0]))
        if f.attr == 'format' and isinstance(base, str):
            # only '{}' positional placeholders occur in options.py
            args = [_ev(a) for a in node.args]
            out, i = [], 0
            for part in base.split('{}'):
                out.append(part)
                if i < len(args):
                    out.append(str(args[i]))
                    i += 1
            return ''.join(out)
        if f.attr == 'keys':
            return base.keys()
        if f.attr == 'partition':
            return base.partition(_ev(node.args[0]))
        if f.attr in ('strip', 'lower'):
            # str.strip / str.lower used as a function reference, not a call
            raise ValueError('method reference, not a call')
        raise ValueError(f'unsupported method call .{f.attr}')
    raise ValueError(f'unsupported call {ast.unparse(node)[:80]}')


def _func_marker(node):
    """Return a short marker for a function reference (callback/process)."""
    if isinstance(node, ast.Name):
        return node.id
    if isinstance(node, ast.Attribute):
        if isinstance(node.value, ast.Name) and node.value.id == 'str':
            return f'str.{node.attr}'
        if isinstance(node.value, ast.Name) and node.value.id == 'shlex':
            return 'shlex.split'
        return f'{ast.unparse(node.value)}.{node.attr}'
    if isinstance(node, ast.Lambda):
        return ('__lambda__', ast.unparse(node))
    raise ValueError(f'not a function reference: {ast.unparse(node)[:80]}')


# ---------------------------------------------------------------------------
# Extraction
# ---------------------------------------------------------------------------

class OptionRec:
    def __init__(self):
        self.short_opts = []
        self.long_opts = []
        self.group = ''
        self.dest = None
        self.action = 'store'
        self.type = None
        self.default = None
        self.has_default = False
        self.default_dynamic = False
        self.const = None
        self.has_const = False
        self.choices = None
        self.metavar = None
        self.nargs = None
        self.help = None
        self.suppressed = False
        self.callback = None
        self.cb_kwargs = {}


ALWAYS_TYPED = ('store', 'append')      # optparse ALWAYS_TYPED_ACTIONS
TYPED = ('store', 'append', 'callback')  # optparse TYPED_ACTIONS
STORE_ACTIONS = ('store', 'store_const', 'store_true', 'store_false',
                 'append', 'append_const', 'count')
ALL_ACTIONS = STORE_ACTIONS + ('callback', 'help', 'version')


def _when_prefix(arg):
    # options.py when_prefix(default): returns the dict used as **kwargs.
    return {
        'default': {},
        'type': 'str',
        'action': 'callback',
        'callback': ('__name__', '_dict_from_options_callback'),
        'callback_kwargs': {
            'allowed_keys': '|'.join(map(re.escape, POSTPROCESS_WHEN)),
            'default_key': arg,
            'multiple_keys': False,
            'append': True,
        },
    }


def _extract_call(call, group_title, out, where):
    """Extract one add_option() call into an OptionRec appended to out."""
    rec = OptionRec()
    rec.group = group_title
    for arg in call.args:
        s = _ev(arg)
        if not isinstance(s, str):
            raise ValueError(f'{where}: option string not a str: {s!r}')
        if s.startswith('--'):
            rec.long_opts.append(s)
        elif s.startswith('-'):
            rec.short_opts.append(s)
        else:
            raise ValueError(f'{where}: bad option string {s!r}')
    kwargs = {}
    for kw in call.keywords:
        if kw.arg is None:
            # **when_prefix('x')
            if (isinstance(kw.value, ast.Call) and isinstance(kw.value.func, ast.Name)
                    and kw.value.func.id == 'when_prefix'):
                kwargs.update(_when_prefix(_ev(kw.value.args[0])))
            else:
                raise ValueError(f'{where}: unsupported **kwargs {ast.unparse(kw.value)[:60]}')
        else:
            kwargs[kw.arg] = kw.value
    # action first (dest/type defaults depend on it)
    if 'action' in kwargs:
        rec.action = _ev(kwargs['action'])
    if rec.action not in ALL_ACTIONS:
        raise ValueError(f'{where}: unknown action {rec.action!r}')
    # type
    if 'type' in kwargs:
        t = kwargs['type']
        if isinstance(t, ast.Name) and t.id in ('int', 'float', 'str'):
            rec.type = {'int': 'int', 'float': 'float', 'str': 'string'}[t.id]
        else:
            v = _ev(t)
            rec.type = 'string' if v == 'str' else v
    elif rec.action in ALWAYS_TYPED:
        rec.type = 'choice' if 'choices' in kwargs else 'string'
    # dest (optparse _check_dest: dest needed when action in STORE_ACTIONS
    # or a type is set; callback without a type keeps dest None)
    if 'dest' in kwargs:
        rec.dest = _ev(kwargs['dest'])
    else:
        if rec.action in STORE_ACTIONS or rec.type is not None:
            if rec.long_opts:
                rec.dest = rec.long_opts[0][2:].replace('-', '_')
            elif rec.short_opts:
                rec.dest = rec.short_opts[0][1]
    # default
    if 'default' in kwargs:
        rec.has_default = True
        try:
            rec.default = _ev(kwargs['default'])
        except Exception:
            rec.default = None
            rec.default_dynamic = True
    # const
    if 'const' in kwargs:
        rec.has_const = True
        try:
            rec.const = _ev(kwargs['const'])
        except Exception:
            rec.const = None
            rec.default_dynamic = True
    if 'choices' in kwargs:
        rec.choices = list(_ev(kwargs['choices']))
        if rec.type is None:
            rec.type = 'choice'
    if 'metavar' in kwargs:
        rec.metavar = _ev(kwargs['metavar'])
    if 'nargs' in kwargs:
        rec.nargs = _ev(kwargs['nargs'])
    else:
        # optparse _check_nargs: TYPED_ACTIONS default to nargs 1
        rec.nargs = 1 if rec.action in TYPED else 0
    if 'help' in kwargs:
        h = _ev(kwargs['help'])
        if h == SUPPRESS:
            rec.suppressed = True
        else:
            rec.help = h
    if 'callback' in kwargs:
        cb = kwargs['callback']
        if isinstance(cb, tuple) and cb and cb[0] == '__name__':
            rec.callback = cb[1]
        elif isinstance(cb, ast.Name):
            rec.callback = cb.id
        elif isinstance(cb, ast.Lambda):
            rec.callback = ('__lambda__', ast.unparse(cb))
        else:
            raise ValueError(f'{where}: odd callback {ast.unparse(cb)[:60]}')
    if 'callback_kwargs' in kwargs:
        raw = kwargs['callback_kwargs']
        if isinstance(raw, dict):
            items = list(raw.items())
        elif isinstance(raw, ast.Dict):
            items = list(zip(raw.keys, raw.values))
        else:
            raise ValueError(f'{where}: callback_kwargs not a dict literal')
        for k, v in items:
            key = _ev(k)
            if key == 'process':
                rec.cb_kwargs[key] = _func_marker(v)
            elif key == 'process_key':
                rec.cb_kwargs[key] = _func_marker(v) if not (
                    isinstance(v, ast.Constant) and v.value is None) else None
            else:
                try:
                    rec.cb_kwargs[key] = _ev(v)
                except Exception as e:
                    raise ValueError(f'{where}: callback_kwarg {key}: {e}')
    out.append(rec)


def _walk_create_parser(fn):
    """Yield (group_title, call) for every static add_option in create_parser."""
    groups = {}   # var name -> (title, description)
    lists = {}    # var name -> list of strings
    for stmt in fn.body:
        if isinstance(stmt, ast.Assign) and isinstance(stmt.value, ast.Call):
            c = stmt.value
            if (isinstance(c.func, ast.Attribute) and c.func.attr == 'OptionGroup'
                    and len(c.args) >= 2):
                title = _ev(c.args[1])
                desc = ''
                if len(c.args) >= 3:
                    desc = _ev(c.args[2])
                for kw in c.keywords:
                    if kw.arg == 'description':
                        desc = _ev(kw.value)
                for t in stmt.targets:
                    if isinstance(t, ast.Name):
                        groups[t.id] = (title, desc)
        if isinstance(stmt, ast.Assign) and isinstance(stmt.value, ast.List):
            for t in stmt.targets:
                if isinstance(t, ast.Name):
                    try:
                        lists[t.id] = [_ev(e) for e in stmt.value.elts]
                    except Exception:
                        pass
    # order in which groups are added to the parser (the trailing
    # parser.add_option_group(...) calls) -- this is the help order.
    add_order = []
    for stmt in fn.body:
        if isinstance(stmt, ast.Expr) and isinstance(stmt.value, ast.Call):
            c = stmt.value
            if (isinstance(c.func, ast.Attribute) and c.func.attr == 'add_option_group'
                    and isinstance(c.func.value, ast.Name) and c.func.value.id == 'parser'
                    and len(c.args) == 1 and isinstance(c.args[0], ast.Name)):
                add_order.append(groups[c.args[0].id][0])
    # direct (non-nested-def) statements, in order
    def walk(node, loop_list=None):
        for ch in ast.iter_child_nodes(node):
            if isinstance(ch, (ast.FunctionDef, ast.AsyncFunctionDef, ast.Lambda)):
                continue
            if isinstance(ch, ast.For) and isinstance(ch.iter, ast.Name) \
                    and ch.iter.id in lists:
                yield from walk(ch, loop_list=ch.iter.id)
                continue
            yield from walk(ch, loop_list)
            if isinstance(ch, ast.Call) and isinstance(ch.func, ast.Attribute) \
                    and ch.func.attr == 'add_option':
                yield ch, loop_list
    for call, loop_list in walk(fn):
        container = call.func.value
        if isinstance(container, ast.Name) and container.id == 'parser':
            group = ''
        elif isinstance(container, ast.Name) and container.id in groups:
            group = groups[container.id][0]
        else:
            raise ValueError(f'add_option on unknown container {ast.unparse(container)[:40]}')
        yield group, call, lists, loop_list
    return groups, add_order


def extract():
    tree = ast.parse(open(SRC).read())
    mod = tree.body
    # _PRESET_ALIASES at module level
    presets = {}
    for node in mod:
        if isinstance(node, ast.Assign):
            for t in node.targets:
                if isinstance(t, ast.Name) and t.id == '_PRESET_ALIASES':
                    presets = {k: list(v) for k, v in _ev(node.value).items()}
    fn = next(n for n in mod if isinstance(n, ast.FunctionDef) and n.name == 'create_parser')
    recs = []
    group_order = []
    add_order = []
    gen = _walk_create_parser(fn)
    group_descs = {}
    try:
        while True:
            group, call, lists, loop_list = next(gen)
            # deprecated_* expansion loops: for opt in deprecated_switches: parser.add_option(opt, ...)
            if loop_list is not None:
                for opt_str in lists[loop_list]:
                    fake = ast.Call(func=call.func, args=[ast.Constant(value=opt_str)],
                                    keywords=call.keywords)
                    _extract_call(fake, group, recs, f'loop {loop_list} {opt_str}')
                continue
            _extract_call(call, group, recs, f'line {call.lineno}')
            if group and group not in group_order:
                group_order.append(group)
    except StopIteration as e:
        groups_map, add_order = e.value
    for _var, (title, desc) in groups_map.items():
        if desc:
            group_descs[title] = desc
    return recs, group_order, presets, add_order, group_descs


# ---------------------------------------------------------------------------
# C++ emission
# ---------------------------------------------------------------------------

def cpp_str(s):
    out = ['"']
    for ch in s:
        if ch == '"':
            out.append('\\"')
        elif ch == '\\':
            out.append('\\\\')
        elif ch == '\n':
            out.append('\\n')
        elif ch == '\r':
            out.append('\\r')
        elif ch == '\t':
            out.append('\\t')
        else:
            out.append(ch)
    out.append('"')
    return ''.join(out)


def cpp_value(v, indent=''):
    if v is None:
        return 'Value::none()'
    if isinstance(v, bool):
        return f"Value::boolean({'true' if v else 'false'})"
    if isinstance(v, int):
        return f'Value::integer({v})'
    if isinstance(v, float):
        return f'Value::real({v!r})'
    if isinstance(v, str):
        return f'Value::string({cpp_str(v)})'
    if isinstance(v, (list, tuple)):
        if not all(isinstance(x, str) for x in v):
            raise ValueError(f'cannot emit non-string list {v!r}')
        inner = ', '.join(f'Value::string({cpp_str(x)})' for x in v)
        return f'Value::list({{{inner}}})'
    if isinstance(v, (set, frozenset)):
        if not all(isinstance(x, str) for x in v):
            raise ValueError(f'cannot emit non-string set {v!r}')
        inner = ', '.join(cpp_str(x) for x in sorted(v, key=str))
        return f'Value::set({{{inner}}})'
    if isinstance(v, dict):
        inner = ', '.join(f'{{{cpp_str(str(k))}, {cpp_value(val)}}}' for k, val in v.items())
        return f'Value::dict({{{inner}}})'
    raise ValueError(f'cannot emit C++ value for {v!r}')


def _cb_field(rec, key, default):
    return rec.cb_kwargs.get(key, default)


def cpp_cb(rec):
    """Emit a positional CallbackSpec literal for rec (C++17: no designated init)."""
    kw = rec.cb_kwargs
    if rec.callback is None:
        return 'CallbackSpec{}'
    append = 1
    if 'append' in kw and isinstance(kw['append'], (bool, int)):
        append = -1 if kw['append'] == -1 else (1 if kw['append'] else 0)
    delim = 'std::nullopt'
    has_delim = 'false'
    if 'delim' in kw:
        d = kw['delim']
        delim = 'std::nullopt' if d is None else f'std::optional<std::string>({cpp_str(d)})'
        has_delim = 'true'
    process = None
    process_lambda = '""'
    if 'process' in kw:
        p = kw['process']
        if isinstance(p, tuple):  # lambda
            process = '"__lambda__"'
            process_lambda = cpp_str(p[1])
        else:
            # normalize function references: str.strip -> strip, etc.
            process = cpp_str({'str.strip': 'strip', 'shlex.split': 'shlex',
                               'str.lower': 'lower'}.get(str(p), str(p)))
    if process is None:
        # Python defaults per callback: list -> str.strip, set -> lower+strip,
        # dict -> None (no processing)
        if rec.callback == '_dict_from_options_callback':
            process = '"none"'
        elif rec.callback == '_set_from_options_callback':
            process = '"lower_strip"'
        else:
            process = '"strip"'
    allowed_values = '{}'
    if 'allowed_values' in kw:
        vals = kw['allowed_values']
        if isinstance(vals, dict):
            vals = list(vals.keys())
        allowed_values = '{' + ', '.join(cpp_str(str(x)) for x in sorted(vals, key=str)) + '}'
    aliases = '{}'
    if 'aliases' in kw:
        aliases = '{' + ', '.join(
            f'{{{cpp_str(str(k))}, {{{", ".join(cpp_str(str(x)) for x in v)}}}}}'
            for k, v in sorted(kw['aliases'].items())) + '}'
    # Python default for _dict_from_options_callback: r'[\w-]+'
    allowed_keys = r'"[\\w-]+"'
    if 'allowed_keys' in kw:
        allowed_keys = cpp_str(str(kw['allowed_keys']))
    delimiter = '":"'
    if 'delimiter' in kw:
        delimiter = cpp_str(str(kw['delimiter']))
    default_key = '{}'
    has_default_key = 'false'
    if 'default_key' in kw:
        dk = kw['default_key']
        if dk is not None:
            if isinstance(dk, str):
                dk = [dk]
            default_key = '{' + ', '.join(cpp_str(str(x)) for x in dk) + '}'
            has_default_key = 'true'
    multiple_keys = 'true' if kw.get('multiple_keys', True) else 'false'
    process_key = '"lower"'
    if 'process_key' in kw:
        pk = kw['process_key']
        pk = {'str.lower': 'lower'}.get(str(pk), pk) if pk is not None else None
        process_key = cpp_str('none' if pk is None else str(pk))
    append_dict = 'false'
    if rec.callback == '_dict_from_options_callback' and 'append' in kw:
        append_dict = 'true' if kw['append'] else 'false'
    alias_opts = '""'
    fields = [str(append), delim, has_delim, process, process_lambda,
              allowed_values, aliases, allowed_keys, delimiter, default_key,
              has_default_key, multiple_keys, process_key, append_dict,
              alias_opts]
    return 'CallbackSpec{' + ', '.join(fields) + '}'


def cpp_option(rec):
    def opt_str_list(xs):
        return '{' + ', '.join(cpp_str(x) for x in xs) + '}'
    cb = rec.callback
    if isinstance(cb, tuple):  # lambda callback (only --write-thumbnail)
        cb_name = '__lambda__'
        cb_lambda = cb[1]
    else:
        cb_name = cb if cb else ''
        cb_lambda = ''
    metavar = rec.metavar
    if metavar is None and rec.type is not None and rec.dest:
        metavar = rec.dest.upper()
    # positional aggregate init (C++17 has no designated initializers);
    # field order must match struct OptionDef in options.hpp
    vals = [
        opt_str_list(rec.short_opts),
        opt_str_list(rec.long_opts),
        cpp_str(rec.group),
        cpp_str(rec.dest) if rec.dest is not None else '""',
        cpp_str(rec.action),
        cpp_str(rec.type) if rec.type else '""',
        'true' if rec.has_default else 'false',
        cpp_value(rec.default),
        'true' if rec.default_dynamic else 'false',
        'true' if rec.has_const else 'false',
        cpp_value(rec.const),
        opt_str_list(rec.choices) if rec.choices is not None else '{}',
        'true' if rec.choices is not None else 'false',
        cpp_str(metavar) if metavar else '""',
        str(rec.nargs),
        cpp_str(rec.help) if rec.help is not None else '""',
        'true' if rec.suppressed else 'false',
        cpp_str(cb_name),
        cpp_str(cb_lambda),
        cpp_cb(rec),
    ]
    return 'OptionDef{' + ', '.join(vals) + '}'


def main():
    recs, group_order, presets, add_order, group_descs = extract()
    groups = [''] + group_order  # '' = ungrouped (parser.option_list)
    if 'Aliases' not in group_order:
        group_order.append('Aliases')
    print(f'options: {len(recs)}')
    print(f'groups (definition order): {len(group_order)}')
    print(f'groups (parser add order): {add_order}') 
    print(f'presets: {sorted(presets)}')
    n_dyn = sum(1 for r in recs if r.default_dynamic)
    print(f'dynamic defaults/consts: {n_dyn}')
    n_supp = sum(1 for r in recs if r.suppressed)
    print(f'suppressed help: {n_supp}')
    cbs = {}
    for r in recs:
        if r.callback:
            name = r.callback[0] if isinstance(r.callback, tuple) else r.callback
            cbs[name] = cbs.get(name, 0) + 1
    print('callbacks:', dict(sorted(cbs.items())))
    lines = []
    lines.append('// Generated by scripts/gen_options_table.py -- DO NOT EDIT BY HAND.')
    lines.append(f'// Source: yt-dlp-src/yt_dlp/options.py ({len(recs)} options, '
                 f'{len(group_order)} groups).')
    lines.append('// Help strings reflect detect_variant() == "unknown" '
                 '(is_non_updateable text); re-run the generator to refresh.')
    lines.append('#pragma once')
    lines.append('#include "options.hpp"')
    lines.append('#include <map>')
    lines.append('#include <string>')
    lines.append('#include <vector>')
    lines.append('')
    lines.append('namespace ytdlp {')
    lines.append('')
    lines.append(f'// {len(recs)} options in create_parser() order.')
    lines.append('inline const std::vector<OptionDef> kOptionDefs = {')
    for r in recs:
        lines.append('    ' + cpp_option(r) + ',')
    lines.append('};')
    lines.append('')
    lines.append('// Group titles in the order the groups are added to the parser.')
    lines.append('inline const std::vector<std::string> kOptionGroupOrder = {')
    for g in add_order:
        lines.append(f'    {cpp_str(g)},')
    lines.append('};')
    lines.append('')
    lines.append('// OptionGroup descriptions (only SponsorBlock has one).')
    lines.append('inline const std::map<std::string, std::string> kOptionGroupDescriptions = {')
    for title in sorted(group_descs):
        lines.append(f'    {{{cpp_str(title)}, {cpp_str(group_descs[title])}}},')
    lines.append('};')
    lines.append('')
    lines.append('// _PRESET_ALIASES from options.py (insertion order kept).')
    lines.append('inline const std::vector<std::pair<std::string, std::vector<std::string>>> kPresetAliases = {')
    for name in presets:
        args = ', '.join(cpp_str(a) for a in presets[name])
        lines.append(f'    {{{cpp_str(name)}, {{{args}}}}},')
    lines.append('};')
    lines.append('')
    lines.append('}  // namespace ytdlp')
    with open(OUT, 'w', encoding='utf-8') as f:
        f.write('\n'.join(lines) + '\n')
    print(f'wrote {OUT}')


if __name__ == '__main__':
    main()

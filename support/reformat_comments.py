#!/usr/bin/env python3
"""Reformat the /* */ comments of the mame/ and mess/ sources.

Rules:
- Multi-line comments are rewritten as:
      /*
       * text
       */
  aligned to the indentation of the line containing the comment.
- Separator lines made only of '*' are removed, both inside comments and
  as standalone comments (e.g. /*********/).
- Leading/trailing blank lines inside a comment are removed and runs of
  blank lines are reduced to one.
- Existing ' * ' prefixes and right box borders ('... *') are removed before
  rewriting. The relative indentation of the text is preserved and tabs
  inside the comment are expanded to spaces (tab size 4).
- A multi-line comment that reduces to a single line becomes /* text */.
- A multi-line comment following code on the same line is moved after it.
- Comments followed by code on the closing line, or inside macros with
  backslash continuations, are left untouched and reported.

Every file is verified: the code with comments removed must be unchanged
(whitespace normalized).
"""

import argparse
import os
import re
import subprocess
import textwrap
import sys

TAB = 4
EXCLUDE = {'mame/cpu/m68000/m68k_in.c'}

TOKEN_RE = re.compile(r'/\*.*?\*/|//(?:[^\n\\]|\\.)*|"(?:[^"\\\n]|\\.)*"?|\'(?:[^\'\\\n]|\\.)*\'?', re.S)


def block_comments(text):
	for m in TOKEN_RE.finditer(text):
		if m.group().startswith('/*'):
			yield m.start(), m.end()


def indent_of(s):
	return s[:len(s) - len(s.lstrip(' \t'))]


def is_sep(s):
	"""Separator line: only '*' (at least two), box corners '\\' or '/' and a right border,
	or a single word of '=', '-', '#' or '~' (at least three)."""
	t = s.strip()
	if not t:
		return False
	if not t.strip('*\\/ \t'):
		return '**' in t or t in ('\\', '/')
	# no internal spaces to keep table underlines like '-----  -----', but allow box borders
	t = t.strip('*').strip()
	if t and not t.strip('=-#~'):
		return '===' in t or '---' in t or '###' in t or '~~~' in t
	return False


FUNC_RE = re.compile(r'^[\w:~.>\-]+\s*(\([^)]*\))?\s*(-+|:)\s')
VERBS = set('''
	add allocate build call called check clear close compute configure convert copy create decode
	draw emulate enable disable encode execute fill find free generate get handle init initialize
	load mark open parse perform process read read/write receive remove render reset return save
	send set shut start stop update write
'''.split())


def is_title(s):
	"""Short noun phrase, not a function description."""
	w = s.split()
	if not 1 <= len(w) <= 8 or s.endswith('.') or FUNC_RE.match(s):
		return False
	return w[0].lower() not in VERBS


class Report:
	def __init__(self):
		self.items = []
		self.counts = {}

	def count(self, key):
		self.counts[key] = self.counts.get(key, 0) + 1

	def add(self, key, path, line, text):
		self.count(key)
		self.items.append((key, path, line, text))


def comment_lines(before_src, body, trailing):
	"""Return the content lines of a multi-line comment and if it mixes starred and not starred lines."""
	raw = body.split('\n')
	n = len(raw)
	pre = before_src.expandtabs(TAB)
	slash_col = len(pre)

	# expand tabs on the absolute line to keep the internal alignment
	lines = []
	first = (before_src + raw[0]).expandtabs(TAB)[slash_col + 2:]
	lines.append(first)
	for i in range(1, n):
		lines.append(raw[i].expandtabs(TAB))
	lines[-1] = lines[-1][:-2]

	# opener '/****' and closer '****/' stars are decoration
	stripped = lines[0].lstrip('*')
	lines[0] = ' ' * (slash_col + 2 + len(lines[0]) - len(stripped)) + stripped
	lines[-1] = lines[-1].rstrip('*')
	# the first line keeps its absolute column for the dedent computation
	if not lines[0].strip():
		lines[0] = ''

	# star prefix: all the non-blank continuation lines start with '*' near the '/*' column
	def star_col(l):
		k = len(l) - len(l.lstrip(' '))
		return k if l[k:k + 1] == '*' else -1

	cont = [l for l in lines[1:] if l.strip() and not is_sep(l)]
	starred = [l for l in cont if 0 <= star_col(l) <= slash_col + 2]
	star_mode = len(cont) > 0 and len(starred) == len(cont)
	# mostly starred: strip the prefix only when aligned under the '*' of '/*',
	# to keep the '* item' lists at other columns
	mixed = len(starred) > 0 and not star_mode and len(starred) * 2 >= len(cont)
	group = [0] * n
	for i in range(1, n):
		k = star_col(lines[i])
		if (star_mode and k >= 0) or (mixed and k == slash_col + 1):
			lines[i] = lines[i][:k] + ' ' + lines[i][k + 1:]
			group[i] = 1 if mixed else 0

	if star_mode:
		# right box border
		opener_sep = not raw[0][2:].strip() or is_sep(raw[0][2:])
		text = [i for i in range(1, n) if lines[i].strip() and not is_sep(lines[i])]
		if text and (len(text) >= 2 or opener_sep) and all(re.search(r'(^|\s)\*\s*$', lines[i]) for i in text):
			for i in range(1, n):
				if '**' not in lines[i]:
					lines[i] = re.sub(r'\*\s*$', '', lines[i])

	# separators
	# '/**' is the function comment opener, the decoration starts from '/***'
	had_sep = raw[0][2:4] == '**' or raw[-1][-3:-2] == '*'
	keep = []
	for i, l in enumerate(lines):
		if is_sep(l):
			had_sep = True
			continue
		# a lone '*' is an empty line
		if l.strip() == '*':
			l = ''
		keep.append((i, l.rstrip()))

	# dedent: first line text starts at column 0, the others keep the relative indentation
	# (in mixed comments the starred and not starred lines are dedented separately)
	d = {}
	for g in (0, 1):
		rest = [len(l) - len(l.lstrip(' ')) for i, l in keep if i > 0 and l and group[i] == g]
		d[g] = min(rest) if rest else 0
		# after code the alignment with the first line depends on the tab size and is unreliable
		if not mixed and keep and keep[0][0] == 0 and keep[0][1] and not (trailing and rest):
			col0 = len(keep[0][1]) - len(keep[0][1].lstrip(' '))
			d[g] = min(d[g], col0) if rest else col0
	out = []
	for i, l in keep:
		if i == 0:
			out.append(l.lstrip(' '))
		else:
			out.append(l[d[group[i]]:])

	# decorations at the line ends, e.g. '**** Change Log ****'
	for k, l in enumerate(out):
		# also with the right border of a box left, e.g. 'Change Log ****      *'
		l = re.sub(r'(?<=\S)\s+[*=#~]{4,}(?:\s+\*)?\s*$', '', l)
		out[k] = re.sub(r'^(\s*)[*=#~]{4,}\s+(?=\S)', r'\1', l)

	# blank lines
	res = []
	for l in out:
		if not l and (not res or not res[-1]):
			continue
		res.append(l)
	while res and not res[-1]:
		res.pop()
	return res, mixed, had_sep


NAME_RE = re.compile(r'^(\w+)\s*(?:\(\))?\s*(?:-+|:)\s*(.*)$')
DECOR_RE = re.compile(r'^([*=\-#~])\1+\s*(.*?)\s*[*=\-#~]{2,}$')
DECOR_LEFT_RE = re.compile(r'^[*=\-#~]{3,}\s+(?=\S)')
DECOR_RIGHT_RE = re.compile(r'(?<=\S)\s+[*=\-#~]{3,}$')


def strip_decor(inner):
	"""Remove the decorations of a one-line comment, also nested like '** --- text --- **'."""
	while True:
		m = DECOR_RE.match(inner)
		t = m.group(2) if m and m.group(2) else inner
		t = DECOR_RIGHT_RE.sub('', DECOR_LEFT_RE.sub('', t))
		if t == inner:
			return t
		inner = t


def strip_filename(res, path):
	"""Remove the name of a file at the start of the comment, e.g. 'artwork.c'."""
	if not res:
		return res
	# also old or wrong names, e.g. 'dsp56kdasm.c' in dsp56dsm.c
	m = re.match(r'^(?:[\w./-]*/)?[\w.+-]+\.(?:c|h|cpp|inc)\s*(?:(?:-+|:)\s*(.*))?$', res[0], re.I)
	if not m:
		return res
	res = ([m.group(1)] if m.group(1) else []) + res[1:]
	while res and not res[0]:
		res = res[1:]
	if res and res[0][:1].islower():
		res[0] = res[0][0].upper() + res[0][1:]
	return res


def header_start(text):
	"""Position of the first line after the license, copyright and thanks lines, skipping blank lines."""
	m = re.match(r'// license:[^\n]*\n// copyright-holders:[^\n]*\n(?:// thanks-to:[^\n]*\n)?(?:[ \t]*\n)*', text)
	return m.end() if m else -1


def is_func_def(lines):
	"""Function definition starting at lines[0]: header without ';' followed by '{'."""
	l = lines[0]
	if not l or l[0] in ' \t#{}/*' or '(' not in l:
		return False
	if re.match(r'^(if|for|while|switch|return|else|do|typedef)\b', l) or '=' in l.split('(')[0]:
		return False
	for s in lines[:6]:
		# a blank line ends the header, e.g. macro invocations without ';'
		if not s.strip():
			return False
		if '{' in s:
			return ';' not in s.split('{')[0]
		if ';' in s:
			return False
	return False


def func_after(text, p):
	"""Position of the function definition after the blank lines at p and its possible names."""
	q = p
	while q < len(text):
		nl = text.find('\n', q)
		if nl < 0:
			nl = len(text)
		if text[q:nl].strip():
			break
		q = nl + 1
	lines = text[q:q + 4000].split('\n')[:7]
	if q >= len(text) or not is_func_def(lines):
		return None, None
	head = lines[0]
	names = set(re.findall(r'\w+', head.split('(')[0])[-1:])
	m = re.match(r'\s*(\w+)', head.split('(', 1)[1])
	if m:
		names.add(m.group(1))
	return q, names


def is_prose(l):
	"""Line that can be joined in a paragraph: not a list item, indented or a table row."""
	return l != '' and not l[0].isspace() and '  ' not in l.strip() and not re.match(r'^([-*+#]|\d+[.)]|\w[.)]\s)', l)


def strip_name(res, names):
	"""Remove the function name repeated at the start of the comment and reflow the first paragraph."""
	m = NAME_RE.match(res[0])
	if not m or m.group(1) not in names:
		return res
	if not m.group(2):
		res = res[1:]
		while res and not res[0]:
			res = res[1:]
	else:
		# paragraph to reflow, wrapped at the width of its longest original line, at least 76
		k = 1
		while k < len(res) and is_prose(res[k]):
			k += 1
		width = max([76] + [len(l) for l in res[:k]])
		par = ' '.join([m.group(2)] + res[1:k])
		res = textwrap.wrap(par, width, break_long_words=False, break_on_hyphens=False) + res[k:]
	if res and res[0][:1].islower():
		res[0] = res[0][0].upper() + res[0][1:]
	return res


OPCODE_DOC_RE = re.compile(r'^\s*([A-Z][A-Z0-9]{1,5}\b[^;{}=]*?)\s*/\*\s*(\d:[^*]*?)\s*\*/\s*$')


def is_code(s):
	s = s.strip()
	return re.search(r'[;{}=()]', s) is not None or re.match(r'^(case\b|[\d.]+$|0x[\da-fA-F]+$)', s) is not None


def resolve_nested_comments(path, text, rep):
	"""Handle the // comments containing /* or */: remove the commented code,
	keep the documentation, e.g. '//ADDC A, data addr /* 1: 0011 0101 */'."""
	out = []
	pos = 0
	for m in TOKEN_RE.finditer(text):
		g = m.group()
		if not g.startswith('//') or ('/*' not in g and '*/' not in g):
			continue
		content = g[2:]
		if '\n' in content or content.rstrip().endswith('\\'):
			continue
		s, e = m.start(), m.end()
		line_start = text.rfind('\n', 0, s) + 1
		own_line = not text[line_start:s].strip()
		inner = [t.strip() for t in re.findall(r'/\*(.*?)\*/', content) if t.strip()]
		code = re.sub(r'/\*.*?\*/', ' ', content).replace('/*', ' ').replace('*/', ' ')
		doc = OPCODE_DOC_RE.match(content)
		out.append(text[pos:s])
		pos = e
		if doc:
			rep.count('opcode_doc_converted')
			out.append('// ' + doc.group(1) + ' (' + doc.group(2) + ')')
		elif is_code(code):
			rep.add('commented_code_removed', path, text.count('\n', 0, s) + 1, g)
			if own_line:
				# remove the whole line
				out[-1] = out[-1][:len(out[-1]) - (s - line_start)]
				pos = min(e + 1, len(text))
			elif inner:
				out.append(('' if out[-1][-1:].isspace() else ' ') + '// ' + ' '.join(inner))
			else:
				out[-1] = out[-1].rstrip(' \t')
		else:
			rep.count('nested_comment_flattened')
			out.append('//' + re.sub(r'\s*(?:/\*|\*/)\s*', ' ', content).rstrip())
	out.append(text[pos:])
	return ''.join(out)


def convert_line_comments(path, text, rep):
	"""Convert the // comments to /* */, except the license, copyright and thanks lines.
	Consecutive // lines with the same indentation become a single multi-line comment."""
	toks = []
	for m in TOKEN_RE.finditer(text):
		g = m.group()
		if not g.startswith('//'):
			continue
		s, e = m.start(), m.end()
		line_start = text.rfind('\n', 0, s) + 1
		before = text[line_start:s]
		# the thanks-to line is part of the MAME header, as the license and copyright lines
		if before == '' and g.startswith(('// license:', '// copyright-holders:', '// thanks-to:')):
			continue
		content = g[2:]
		# continuation lines and nested comment markers cannot be converted safely
		if '\n' in content or content.rstrip().endswith('\\') or '/*' in content or '*/' in content:
			rep.add('line_comment_kept', path, text.count('\n', 0, s) + 1, g)
			continue
		toks.append((s, e, line_start, before, content))

	out = []
	pos = 0
	i = 0
	while i < len(toks):
		s, e, line_start, before, content = toks[i]
		if before.strip():
			# after code
			c = content.lstrip('/').strip()
			out.append(text[pos:s].rstrip(' \t') if not c else text[pos:s])
			if c:
				# a space between the code and the comment
				out.append(('' if out[-1][-1:].isspace() or not out[-1] else ' ') + '/* ' + c + ' */')
			pos = e
			rep.count('line_comment_after_code')
			i += 1
			continue
		# run of // lines with the same indentation
		j = i + 1
		while j < len(toks) and not toks[j][3].strip() and toks[j][3] == before and toks[j][2] == toks[j - 1][1] + 1:
			j += 1
		lines = []
		for k in range(i, j):
			c = toks[k][4]
			t = c.lstrip('/')
			# lines of only '/' are separators
			lines.append('***' if not t.strip() and len(c) - len(t) >= 2 else t.rstrip())
		out.append(text[pos:s])
		if j - i == 1:
			c = lines[0].strip()
			if c and c != '***':
				out.append('/* ' + c + ' */')
				pos = toks[i][1]
			else:
				# empty or separator: remove the line
				out[-1] = out[-1][:len(out[-1]) - len(before)]
				pos = min(toks[i][1] + 1, len(text))
		else:
			out.append('/*\n' + '\n'.join(before + l for l in lines) + '\n' + before + '*/')
			pos = toks[j - 1][1]
		rep.count('line_comment_own_line')
		i = j
	out.append(text[pos:])
	return ''.join(out)


def merge_single_blocks(text):
	"""Merge the runs of decorated one-line comments at column 0 in a single comment, e.g.
	/** Name() ****/
	/** Description. **/
	/*****************/"""
	out = []
	pos = 0
	run = []

	def decorated(s, e):
		inner = text[s + 2:e - 2].strip()
		return text[s:s + 3] == '/**' or text[e - 3:e] == '**/' or is_sep(inner) or (inner != '' and not inner.strip('*'))

	def flush():
		nonlocal pos
		if len(run) >= 2 and any(decorated(s, e) for s, e in run):
			body = []
			for s, e in run:
				inner = text[s + 2:e - 2]
				if inner.strip() and not inner.strip().strip('*'):
					body.append('***')
					continue
				inner = re.sub(r'^\*+', '', inner)
				inner = re.sub(r'\s*\*+\s*$', '', inner.rstrip())
				body.append(inner.rstrip())
			out.append(text[pos:run[0][0]])
			out.append('/*\n' + '\n'.join(body) + '\n*/')
			pos = run[-1][1]
		run.clear()

	for s, e in block_comments(text):
		alone = (s == 0 or text[s - 1] == '\n') and (e == len(text) or text[e] == '\n') and '\n' not in text[s:e]
		if not alone:
			flush()
			continue
		if run and run[-1][1] + 1 != s:
			flush()
		run.append((s, e))
		# a separator after some text closes the box
		inner = text[s + 2:e - 2].strip()
		if (is_sep(inner) or (inner != '' and not inner.strip('*'))) and any(text[a + 2:b - 2].strip().strip('*') for a, b in run[:-1]):
			flush()
	flush()
	out.append(text[pos:])
	return ''.join(out)


def reformat(path, text, rep):
	text = resolve_nested_comments(path, text, rep)
	text = convert_line_comments(path, text, rep)
	text = merge_single_blocks(text)
	hs = header_start(text)
	done = []      # complete output lines
	cur = ''       # current partial output line
	pos = 0

	def emit(s):
		nonlocal cur
		parts = s.split('\n')
		cur += parts[0]
		for p in parts[1:]:
			done.append(cur)
			cur = p

	def lineno(i):
		return text.count('\n', 0, i) + 1

	def skip_line(line_end):
		"""Remove the whole line, and a following blank line if the previous one is blank."""
		nonlocal cur
		cur = ''
		p = min(line_end + 1, len(text))
		if p < len(text) and (not done or not done[-1].strip()):
			nl = text.find('\n', p)
			if nl >= 0 and not text[p:nl].strip():
				p = nl + 1
		return p

	def is_sep_line(a, b):
		l = text[a:b].strip()
		if not (l.startswith('/*') and l.endswith('*/')) or len(l) < 4:
			return False
		inner = l[2:-2].strip()
		return inner != '' and (not inner.strip('*') or is_sep(inner))

	def emit_func_comment(res, q, names):
		"""Function comment: always multi-line with '/**', attached to the function."""
		res = strip_name(res, names)
		# capitalize a plain first word, but not identifiers like 'cdrom_get_track' or 'i8085'
		if res and re.match(r'^[a-z]+[,:;.]?(\s|$)', res[0]):
			res[0] = res[0][0].upper() + res[0][1:]
		if not res:
			# only the name: remove the comment and its line
			return q
		block = ['/**'] + [' * ' + l if l else ' *' for l in res] + [' */']
		emit('\n'.join(block))
		return q - 1

	for s, e in block_comments(text):
		if s < pos:
			continue
		emit(text[pos:s])
		pos = s
		body = text[s:e]
		line_start = text.rfind('\n', 0, s) + 1
		line_end = text.find('\n', e)
		if line_end < 0:
			line_end = len(text)
		before_src = text[line_start:s]
		after = text[e:line_end]
		multi = '\n' in body
		has_code_before = cur.strip() != ''
		has_code_after = after.strip() != ''
		header = line_start == hs and before_src.strip() == ''
		col0 = before_src == '' and cur == ''

		if not multi:
			inner = body[2:-2].strip()
			# empty comments like /**/ are kept
			if not inner:
				continue
			if not inner.strip('*') or is_sep(inner):
				if has_code_after:
					rep.add('sep_code_after', path, lineno(s), body)
					continue
				if has_code_before:
					cur = cur.rstrip()
					pos = e
					rep.count('sep_trailing_removed')
					continue
				pos = skip_line(line_end)
				rep.count('sep_line_removed')
				continue
			if has_code_before or has_code_after:
				stripped = strip_decor(inner)
				if stripped != inner:
					rep.count('single_trimmed')
					emit('/* ' + stripped + ' */')
					pos = e
				continue
			stripped = strip_decor(inner)
			decorated = stripped != inner
			inner = stripped
			if header:
				res = strip_filename([inner], path)
				if not res:
					pos = skip_line(line_end)
					continue
				rep.count('header_multi')
				emit('\n'.join(['/*'] + [' * ' + l for l in res] + [' */']))
				pos = e
				continue
			if col0:
				# title between separator lines or decorated
				prev_start = text.rfind('\n', 0, max(line_start - 1, 0)) + 1
				next_end = text.find('\n', line_end + 1)
				if next_end < 0:
					next_end = len(text)
				had_sep = decorated or (line_start > 0 and is_sep_line(prev_start, line_start - 1)) or is_sep_line(line_end + 1, next_end)
				if had_sep and is_title(inner):
					rep.add('title_removed', path, lineno(s), inner)
					pos = skip_line(line_end)
					continue
				q, names = func_after(text, line_end + 1)
				if q is not None:
					rep.count('func_comment')
					pos = emit_func_comment([inner], q, names)
					continue
			# padding of the box borders
			new = '/* ' + inner + ' */'
			if new != body:
				rep.count('single_trimmed')
				emit(new)
				pos = e
			continue

		# inside a #define with continuations the comment cannot be moved or split
		logical_start = line_start
		while logical_start > 0:
			prev = text.rfind('\n', 0, logical_start - 1) + 1
			if not text[prev:logical_start - 1].endswith('\\'):
				break
			logical_start = prev
		if text[logical_start:s].lstrip().startswith('#') and re.search(r'\\\n', text[logical_start:line_end + 1]):
			rep.add('macro', path, lineno(s), body.split('\n')[0])
			continue
		if has_code_after:
			rep.add('code_after', path, lineno(s), body.split('\n')[0] + ' ... ' + after.strip())
			continue

		res, mixed, had_sep = comment_lines(before_src, body, has_code_before)
		if mixed:
			rep.add('mixed_star', path, lineno(s), body.split('\n')[0])

		if header:
			res = strip_filename(res, path)
		pos = line_end
		if not res:
			rep.count('multi_removed')
			if has_code_before:
				cur = cur.rstrip()
			else:
				pos = skip_line(line_end)
			continue

		# section titles in decorated boxes don't add information
		if header:
			rep.count('header_multi')
			emit('\n'.join(['/*'] + [' * ' + l if l else ' *' for l in res] + [' */']))
			continue

		if len(res) == 1 and had_sep and col0:
			if is_title(res[0]):
				rep.add('title_removed', path, lineno(s), res[0])
				pos = skip_line(line_end)
				continue
			rep.add('title_kept', path, lineno(s), res[0])

		if col0:
			q, names = func_after(text, line_end + 1)
			if q is not None:
				rep.count('func_comment')
				pos = emit_func_comment(res, q, names)
				continue

		if len(res) == 1:
			rep.count('multi_to_single')
			emit('/* ' + res[0] + ' */')
			continue

		if has_code_before:
			rep.count('multi_moved')
			ind = indent_of(cur)
			done.append(cur.rstrip())
			cur = ind
		else:
			rep.count('multi_reformatted')
			ind = cur
		block = ['/*'] + [ind + (' * ' + l if l else ' *') for l in res] + [ind + ' */']
		emit('\n'.join(block))

	emit(text[pos:])
	done.append(cur)
	return '\n'.join(done)


def normalize(text):
	"""Code with comments removed and whitespace normalized."""
	t = TOKEN_RE.sub(lambda m: ' ' if m.group().startswith(('/*', '//')) else m.group(), text)
	t = re.sub(r'[ \t]*\n\s*', '\n', t)
	t = re.sub(r'[ \t]+', ' ', t)
	return t.strip()


def read(path):
	data = open(path, 'rb').read()
	try:
		return data.decode('utf-8'), 'utf-8'
	except UnicodeDecodeError:
		return data.decode('latin-1'), 'latin-1'


def gcc_strip(text, enc):
	r = subprocess.run(['gcc', '-fpreprocessed', '-dD', '-E', '-P', '-x', 'c', '-'], input=text.encode(enc), capture_output=True)
	return re.sub(rb'\s+', b' ', r.stdout).strip()


def main():
	ap = argparse.ArgumentParser()
	ap.add_argument('paths', nargs='*', default=['mame', 'mess'])
	ap.add_argument('--dry-run', action='store_true')
	ap.add_argument('--gcc', action='store_true', help='also verify with gcc -fpreprocessed (slow)')
	ap.add_argument('--report', default='/tmp/advancemame/comments_report.txt')
	args = ap.parse_args()

	files = subprocess.run(['git', 'ls-files', '--'] + args.paths, capture_output=True, text=True, check=True).stdout.split('\n')
	files = [f for f in files if f.endswith(('.c', '.h')) and f not in EXCLUDE]

	rep = Report()
	errors = 0
	changed = 0
	for f in files:
		text, enc = read(f)
		new = reformat(f, text, rep)
		if new == text:
			continue
		if normalize(new) != normalize(text):
			print('ERROR code changed: ' + f, file=sys.stderr)
			errors += 1
			continue
		if args.gcc and gcc_strip(new, enc) != gcc_strip(text, enc):
			print('ERROR gcc code changed: ' + f, file=sys.stderr)
			errors += 1
			continue
		changed += 1
		if not args.dry_run:
			open(f, 'wb').write(new.encode(enc))

	os.makedirs(os.path.dirname(args.report), exist_ok=True)
	with open(args.report, 'w') as r:
		for key, path, line, t in sorted(rep.items):
			r.write('%s %s:%d %s\n' % (key, path, line, t.strip()[:100]))
	print('files: %d, changed: %d, errors: %d' % (len(files), changed, errors))
	for k in sorted(rep.counts):
		print('  %s: %d' % (k, rep.counts[k]))
	print('report: ' + args.report)
	return 1 if errors else 0


if __name__ == '__main__':
	sys.exit(main())

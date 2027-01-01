# Native word-hyphenation data

Portals uses the American English and Russian patterns from
[tex-hyphen](https://github.com/hyphenation/tex-hyphen/tree/5684c0f51c0b81133db2efbe60a408b4155a3ff5),
pinned at `5684c0f51c0b81133db2efbe60a408b4155a3ff5`. No TeX interpreter,
dictionary process, network service or runtime file loading is required.

The unmodified upstream files are `upstream/hyph-en-us.tex`
and `upstream/hyph-ru.tex`. Their leading comments preserve the
original authors, versions, notices, language minima and upstream provenance.
The English patterns are copyright Gerard D.C. Kuiken (1990, 2004, 2005), with
permission to copy and distribute with or without modification in any medium
without royalty when the copyright and permission notices are retained.
The Russian patterns are copyright Alexander I. Lebedev (1999–2003), under
LPPL 1.2 or later. This distribution includes the complete `LPPL-1.3c.txt` license.
These data licenses are separate from the library's BSL-1.0 implementation license.

## Modified representation

`generated/en_us.inc` and `generated/ru.inc` are renamed derived representations,
not replacement TeX files. `tools/generate_hyphenation.py` converts the pinned
patterns into immutable arrays of trie nodes and weights. It folds no input
spelling and changes no source word. Exact-word hyphenation exceptions become
anchored patterns with overriding weights; the API enforces the original language
left/right minima. Patterns containing authored hyphens/dashes are omitted because
such input words are deliberately unsupported by the API. No other pattern or
exception is removed or edited. The generator performs no downloads.

The generated headers retain their original author notices and identify this
modified representation. The upstream authors do not provide support for the
Portals representation; issues with it belong in the Portals project.
The complete unmodified upstream files, this change description, the generated
representation, `generated/manifest.json` hash manifest and LPPL text accompany
the installed SDK and offline HTML reference. The manifest records exact source
and output SHA256 values, node counts and language minima.

Regenerate from a source checkout with `python tools/generate_hyphenation.py`;
use `--check` for comparison without writes and `--help` / `--help-ru` for the full
CLI contract. The SDK also carries the generator under `hyphenation/tools`;
when using that copy, pass `--source-dir` and `--output-dir` explicitly.

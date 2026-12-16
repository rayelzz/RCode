The differential test of the syntax lexer (tests/unit/test_syntax.c).

- corpus.txt: the files lexed, relative to the repository: files already in it, one to
  three per language; winc-tests/ (the inputs of Winc's own lexer tests); samples/ (short
  files for languages the repository has none of).
- expected.txt: what Winc's winc-syntax (https://github.com/DEEIX-AI/Winc, Apache-2.0)
  makes of them, written by tools/winc-syntax-dump. Per file "F name language", per line
  "L tag a b count start,end,kind ...", the state the line starts in and its tokens in
  code point offsets.

The standalone check requires the files under `tests/unit/data/syntax/`: a fresh
checkout includes 55 fixtures and compares 308 lines. The remaining corpus entries
refer to supplemental source and dependency snapshots from the original workspace.
The test compares those too when present, but reports them separately when absent.
An unavailable checked-in fixture fails the test; a run that opens no files cannot pass.
Both LF and CRLF checkouts are supported.

Regenerate with the full referenced corpus available after changing it or updating Winc
(Rust 1.98 or later):

    cd tools/winc-syntax-dump && cargo build --release
    ./target/release/syndump $(cat ../../tests/unit/data/syntax/corpus.txt) > ../../tests/unit/data/syntax/expected.txt

(run it from the repository root so the corpus paths resolve: cd back up first and call the
binary by its path.)

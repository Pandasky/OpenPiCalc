"""Allocation failure fixes for the pinned Giac and generated Flex copies only."""
from pathlib import Path


def patch(path, edits):
    data = path.read_bytes()
    for old, new in edits:
        if data.count(old) != 1:
            raise SystemExit(f"Unexpected source in {path.name}: {old!r}")
        data = data.replace(old, new)
    path.write_bytes(data)


def patch_giac(src: Path):
    # imvector aliases its inline storage with the heap pointer. Publishing a
    # positive size before new[] succeeds leaves invalid pointers on unwind.
    flip = b"_taille=(_taille?-_taille:immvector_max);"
    allocate = b"n=nextpow2(n);\n\t_Tp * _newbegin = new _Tp[n];"
    patch(src / "vector.h", [(flip+b"\n\t"+allocate, allocate+b"\n\t"+flip)])

    # libbf reports a failed conversion with nullptr. The Giac shims pass
    # the returned string directly to strcpy/fprintf.
    patch(src / "bf2gmp.h", [
        (b'#include "string.h"', b'#include "string.h"\n#include <new>'),
        *[(call+use, call+b"  if (!ptr) throw std::bad_alloc();\n"+use)
          for call, use in (
              (b"BF_FTOA_FORMAT_FRAC);\n", b"  strcpy(s,ptr);"),
              (b"BF_FTOA_FORMAT_FRAC);\n", b'  fprintf(f,"%s",ptr);'),
              (b"base, prec,round);\n", b"  strcpy(s,ptr);"))]
    ])

    # The second pass for the imaginary unit temporarily redirects the log.
    # Both passes own a reentrant scanner. Release it when parsing throws.
    patch(src / "gen.cc", [
        (b"res=giac_yyparse(scanner);", b"""try { res=giac_yyparse(scanner); }
      catch (...) {
        delete_lexer_string(state,scanner);
        i_sqrt_minus1(isqrt,contextptr);
        throw;
      }"""),
        (b"YY_BUFFER_STATE state2=set_lexer_string(s,scanner2,contextptr);\n\t      res=giac_yyparse(scanner2);",
         b"""YY_BUFFER_STATE state2=nullptr;
              try {
                state2=set_lexer_string(s,scanner2,contextptr);
                res=giac_yyparse(scanner2);
              } catch (...) {
                if (state2) delete_lexer_string(state2,scanner2);
#ifndef NSPIRE
                logptr(log,contextptr);
#endif
                i_sqrt_minus1(isqrt,contextptr);
                throw;
              }""")
    ])


def patch_flex(src: Path):
    # Flex's default null checks call exit(). Throw before assigning failed
    # reallocations and free each resource until ownership reaches the scanner.
    patch(src / "input_lexer.cc", [
        (b"void *yyalloc (yy_size_t  size , yyscan_t yyscanner)",
         b"""#include <new>
// Single-session diagnostic. Only the scanner uses this one-shot budget.
static int scanner_budget = -1;
extern "C" int openpicalc_scanner_budget(int count) {
    int previous=scanner_budget;
    scanner_budget=count;
    return previous;
}
static void *scanner_allocate(void *ptr, yy_size_t size) {
    const bool deny=scanner_budget==0;
    if (scanner_budget>=0) --scanner_budget;
    void *p=deny ? nullptr : realloc(ptr,size);
    if (!p && size) throw std::bad_alloc();
    return p;
}
void *yyalloc (yy_size_t  size , yyscan_t yyscanner)"""),
        (b"return malloc(size);", b"return scanner_allocate(nullptr,size);"),
        (b"return realloc(ptr, size);", b"return scanner_allocate(ptr,size);"),
        (b"yy_switch_to_buffer( b , yyscanner );",
         b"try { yy_switch_to_buffer(b,yyscanner); } catch (...) { yyfree(b,yyscanner); throw; }"),
        (b"b = yy_scan_buffer( buf, n , yyscanner);",
         b"try { b=yy_scan_buffer(buf,n,yyscanner); } catch (...) { yyfree(buf,yyscanner); throw; }"),
        (b"YY_BUFFER_STATE state=yy_scan_string(lexer_string.c_str(),scanner);",
         b"""YY_BUFFER_STATE state;
      try { state=yy_scan_string(lexer_string.c_str(),scanner); }
      catch (...) { yylex_destroy(scanner); throw; }""")
    ])

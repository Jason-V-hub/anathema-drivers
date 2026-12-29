// Broadwell's command checker isn't there yet: until then every job of a client is refused. SPDX-License-Identifier: MIT
#include "hgt_parse.h"
void hgtParseBegin(HgtParse *p) { p->at = p->first; p->progLen = 0; p->why = nullptr; p->badVa = p->badCmd = 0; }
int hgtParseBatch(HgtParse *p, uint32_t va, uint32_t) { p->badVa = va; p->why = "no command checker for this chip yet"; return HP_REFUSED; }
int hgtParseEnd(HgtParse *p) { p->why = "no command checker for this chip yet"; return HP_REFUSED; }

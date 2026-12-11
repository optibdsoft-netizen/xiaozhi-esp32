# Hooks the v5 screen extras (opti_screen.h) into the OPTI face (opti_eyes.h)
import re
import sys

p = sys.argv[1]
s = open(p, encoding='utf-8').read()


def add_after(pattern, extra):
    """put `extra` on new lines after the one line matching `pattern`, with the same indent"""
    global s
    m = list(re.finditer(r'^([ \t]*)' + pattern + r'[^\n]*\n', s, re.M))
    assert len(m) == 1, (pattern, len(m))
    ind = m[0].group(1)
    add = ''.join(ind + line + '\n' for line in extra)
    s = s[:m[0].end()] + add + s[m[0].end():]


add_after(re.escape('#include "opti_servo.h"'), ['#include "opti_screen.h"'])
add_after(re.escape('StartOptiNotify();'), ['opti_screen::Init([this]() { return asleep_; });'])
add_after(re.escape('SpiLcdDisplay::SetChatMessage(role, content);'), [
    'if (role && content && strcmp(role, "assistant") == 0) {',
    '    DisplayLockGuard lock(this);',
    "    if (opti_screen::OnSentence(content) == opti_screen::kOrder) Arm('h');",
    '}',
])
add_after(re.escape('if (listening_ || speaking_) { Wake(); gx_ = 0; gy_ = 0; }'), ['opti_screen::OnStatus(listening_, speaking_);'])
open(p, 'w', encoding='utf-8').write(s)
print('v5 hooks added')

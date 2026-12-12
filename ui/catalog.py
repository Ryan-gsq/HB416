import json, pathlib
actions=[line.split('|') for line in pathlib.Path('ui/catalog.txt').read_text().splitlines() if line and not line.startswith('#')]
assert all(len(row)==3 for row in actions)
assert len({row[0] for row in actions})==len(actions)
def arr(rs,i):return json.dumps([r[i] for r in rs],ensure_ascii=False).replace('[','{').replace(']','}')
with open('ui/Catalog.java','w') as f:
    print('// Generated from catalog.txt\npackage local.hb416.settings; class Catalog {',file=f)
    print('static final String[] actions=%s, actionsText=%s;'%(arr(actions,0),arr(actions,1)),file=f)
    print('}',file=f)
with open('catalog.h','w') as f:
    print('// Generated from ui/catalog.txt\nstatic const struct {const char *id,*cmd;} actions[]={',file=f)
    for id,_,cmd in actions:
        if cmd[0] not in '@-':cmd='/system/bin/input '+('keycombination ' if ' ' in cmd else 'keyevent ')+cmd
        print('{"%s","%s"},'%(id,cmd),file=f)
    print('};',file=f)
opts=[l.split('|') for l in pathlib.Path('ui/options.txt').read_text().splitlines()]
with open('ui/Options.java','w') as f:
    print('// Generated from options.txt\npackage local.hb416.settings; class Options {',file=f)
    for i,name in enumerate(['id','label','defaults','low','high','unit']):
        if 2<=i<=4:print('static final int[] '+name+'={'+','.join(o[i] for o in opts)+'};',file=f)
        else:print('static final String[] '+name+'='+arr(opts,i)+';',file=f)
    print('}',file=f)
with open('options.h','w') as f:
    print('// Generated from ui/options.txt\n#pragma once\n#include <string.h>\ntypedef struct { int '+','.join(o[0] for o in opts)+'; } Options;',file=f)
    print('#define INITIAL_OPTIONS (Options){'+','.join('.'+o[0]+'='+o[2] for o in opts)+'}',file=f)
    print('static Options opt=INITIAL_OPTIONS;\nstatic inline void set_option(Options *out,const char*name,int value){',file=f)
    for k,_,v,lo,hi,_ in opts:print(f' if (!strcmp(name,"{k}") && value>={lo} && value<={hi})out->{k}=value;',file=f)
    print('}',file=f)

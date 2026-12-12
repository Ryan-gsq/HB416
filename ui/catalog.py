import json, pathlib
actions=[line.split('|') for line in pathlib.Path('ui/catalog.txt').read_text().splitlines() if line and not line.startswith('#')]
assert all(len(row)==3 for row in actions)
assert len({row[0] for row in actions})==len(actions)
assert actions[0][2] == '-' and len(actions) <= 256
defaults = ("home", "recent", "prev", "next")
indexes = [next(i for i, row in enumerate(actions) if row[0] == key) for key in defaults]
def arr(rs,i):return json.dumps([r[i] for r in rs],ensure_ascii=False).replace('[','{').replace(']','}')
with open('ui/Catalog.java','w') as f:
    print('// Generated from catalog.txt\npackage local.hb416.settings; class Catalog {',file=f)
    print('static final String[] actions=%s, actionsText=%s;'%(arr(actions,0),arr(actions,1)),file=f)
    print("static final String[] defaults={"+",".join(map(json.dumps,defaults))+"};",file=f)
    print("static final int[][] chords={", file=f)
    for _, _, cmd in actions:
        codes = [] if cmd == "-" else list(map(int,cmd.lstrip("@").split()))
        assert len(set(codes)) == len(codes) <= 4 and all(0 < k < 768 for k in codes)
        print("{"+",".join(map(str,codes))+"},", file=f)
    print("}; static final boolean[] remote={"+",".join(str(c.startswith('@')).lower() for _,_,c in actions)+"};}",file=f)
with open('catalog.h','w') as f:
    print('// Generated from ui/catalog.txt\nstatic const char *const actions[]='+arr(actions,0)+';',file=f)
    print("#define DEFAULT_SWIPES {"+",".join(map(str,indexes))+"}",file=f)
opts=[l.split('|') for l in pathlib.Path('ui/options.txt').read_text().splitlines()]
assert all(len(o)==7 and int(o[3]) <= int(o[2]) <= int(o[4]) for o in opts)
assert len({o[0] for o in opts}) == len(opts)
with open('ui/Options.java' ,'w') as f:
    print('// Generated from options.txt\npackage local.hb416.settings; class Options {',file=f)
    for i,name in enumerate(['id','label','defaults','low','high','unit','group']):
        if 2<=i<=4:print('static final int[] '+name+'={'+','.join(o[i] for o in opts)+'};',file=f)
        else:print('static final String[] '+name+'='+arr(opts,i)+';',file=f)
    print('static final int cmd='+str([o[0] for o in opts].index('cmd'))+';}',file=f)
with open('options.h' ,'w') as f:
    print('// Generated from ui/options.txt\n#pragma once\n#include <string.h>\ntypedef struct { int '+','.join(o[0] for o in opts)+'; } Options;',file=f)
    print('#define INITIAL_OPTIONS (Options){'+','.join('.'+o[0]+'='+o[2] for o in opts)+'}',file=f)
    print('static Options opt=INITIAL_OPTIONS;\nstatic inline void set_option(Options *out,const char*name,long value){',file=f)
    for k,_,v,lo,hi,_,_ in opts:print(f' if (!strcmp(name,"{k}"))out->{k}=value<{lo}?{lo}:value>{hi}?{hi}:value;',file=f)
    print('}',file=f)

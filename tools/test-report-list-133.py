"""Run isolated native models; never opens a physical drive, COM or downloader."""
from pathlib import Path
import ast,hashlib,json,struct,subprocess,sys,shutil,os
r=Path(__file__).resolve().parents[1];b=r/'tests/native/build/report-list-133';b.mkdir(parents=True,exist_ok=True)
e=r/'tests/native/build/report-list-results';e.mkdir(parents=True,exist_ok=True)
gcc=(os.environ.get('CC') or shutil.which('gcc') or 'gcc')
flags=['-std=c99','-O1','-Wall','-Wextra','-Werror','-DATE_BOARD_ROLE=1','-DATE_HOST_RTOS=1','-DATE_HOST_SWD_DIAGNOSTIC_ONLY=0','-DATE_LONGREAD_CONST64=1']
for n in ['STATUS','GUIDE','BIG_HELP','CATALOG','SELECTED','CHECKS','CHECKS_UI','REPORT','REPORT_VIEW','REPORT_TOOLS_UI','REPORT_SAVE_UI','REPORT_LIST']:flags+=['-DATE_'+n+'_CONST64_CONTROL=1']
def includes(mock):return sum((['-I',str(r/p)] for p in [mock,'Core/Inc','BSP/Inc','App/Inc','Components/Inc','ThirdParty/FatFs','ThirdParty/LVGL']),[])
records=[]
def run(cmd,name):
    p=subprocess.run(cmd,capture_output=True,text=True,timeout=90)
    (e/(name+'.log')).write_text(p.stdout+p.stderr,encoding='utf-8')
    assert p.returncode==0,(name,p.stdout[-1500:],p.stderr[-3000:])
    return p.stdout
guard='Components/Src/job_guard_report_list.c'
def compile_exe(name,sources,mock='tests/native/ui_mock',extra=[]):
    exe=b/(name+'.exe');run([gcc,*flags,*includes(mock),*[str(r/p) for p in sources],*extra,'-o',str(exe)],name+'-compile');return exe
group=sys.argv[1] if len(sys.argv)>1 else 'all'
if group in ('all','routing'):
    script=ast.parse((r/'tools/test-screen-report-save-routing.py').read_text(encoding='utf-8-sig'))
    for name,file,mock in [('entry','test_report_list_entry.c','tests/native/mock'),('runtime','test_report_list_runtime.c','tests/native/ui_mock')]:
        call=next(n for n in script.body if isinstance(n,ast.Expr) and isinstance(n.value,ast.Call) and getattr(n.value.func,'id','')=='run_suite' and ast.literal_eval(n.value.args[0])==name).value
        cases=ast.literal_eval(call.args[3]);exe=compile_exe(name,[guard,'tests/native/'+file],mock)
        if name=='runtime':cases+=['list_normal','list_wrap','list_directory','list_size','list_invalid','list_race','list_pending','list_file','list_legacy','list_init','list_queue_fail','list_finish_race']
        for case in cases:run([str(exe),case],name+'-'+case)
        records.append({'suite':name,'cases':len(cases)});print(name,len(cases),'PASS',flush=True)
    # Existing dispatch fixture now sends y through its proven history paths.
    t=(r/'tests/native/test_report_list_entry.c').read_text(encoding='utf-8').replace("send_byte('e')","send_byte('y')").replace("g_queue_byte='e'","g_queue_byte='y'")
    f=b/'entry-y.c';f.write_text(t.replace('../../App/Src/','../../../../../App/Src/'),encoding='utf-8')
    # Keep include relative to actual fixture directory instead of build depth.
    f.write_text(t.replace('../../App/Src/app_baseline_report_list_const64.c',(r/'App/Src/app_baseline_report_list_const64.c').as_posix()),encoding='utf-8')
    exe=compile_exe('entry-y',[guard,str(f)],'tests/native/mock')
    for case in ['history_dispatch','history_pending','history_runtime_refuse']:run([str(exe),case],'entry-y-'+case)
    for macro in ['REPORT_LIST','REPORT_SAVE_UI','REPORT_VIEW','CHECKS','SELECTED','CATALOG']:
        args=[x for x in flags if x!='-DATE_'+macro+'_CONST64_CONTROL=1']
        p=subprocess.run([gcc,*args,*includes('tests/native/mock'),'-fsyntax-only',str(r/'tests/native/test_report_list_entry.c')],capture_output=True,text=True)
        assert p.returncode!=0 and 'CONST64' in p.stderr; (e/('guard-'+macro+'.log')).write_text(p.stderr,encoding='utf-8')
    records.append({'suite':'new-dispatch-and-guards','cases':9})
if group in ('all','io'):
    prefix=(r/'tools/test-tf-make.py').read_text(encoding='utf-8-sig').split('\ncases = [',1)[0]
    ns={'__file__':str(r/'tools/test-tf-make.py')};exec(compile(prefix,'fat-fixture','exec'),ns)
    reference=(r/'tests/fixtures/report-v1-reference.txt').read_bytes()
    tree=ast.parse((r/'tools/test-report-view-read.py').read_text(encoding='utf-8-sig'));function=next(n for n in tree.body if isinstance(n,ast.FunctionDef) and n.name=='fixture')
    env={'ns':ns,'reference':reference,'struct':struct};exec(compile(ast.Module(body=[function],type_ignores=[]),'history-fixture','exec'),env)
    shared=[guard,'App/Src/app_report_list_save.c','App/Src/app_report_list_read.c','BSP/Src/bsp_tf_diskio.c','Components/Src/crc32_stream.c','ThirdParty/FatFs/ff.c']
    exe=compile_exe('save-io',shared+['tests/native/test_report_list_save_io.c'],extra=['-DATE_NATIVE_REAL_REPORT_IO=1','-Wl,--wrap=f_read'])
    for mode in ['normal','failed_check','no_card','write_once','log_fail','reader_error','queue_fail','stale']:
        disk=env['fixture'](fat32=True);p=b/(mode+'.img');p.write_bytes(disk)
        run([str(exe),str(p),mode],'save-io-'+mode);before=p.read_bytes();run([str(exe),str(p),'fresh'],'save-io-'+mode+'-fresh');assert p.read_bytes()==before
    records.append({'suite':'writer-reader-runtime-FatFs','cases':16})
    exe=compile_exe('list-io',shared+['tests/native/test_report_list_io.c'],extra=['-DATE_NATIVE_REAL_REPORT_IO=1','-Wl,--wrap=f_read,--wrap=f_stat'])
    for mode in ['normal','empty','max','no_card','invalid_size','directory','bad_format','changed','removed','read_fail','stat_fail','budget','log_start','log_summary','tick_wrap']:
        disk=env['fixture'](fat32=True,missing=True)
        reserved=struct.unpack_from('<H',disk,14)[0];fat=struct.unpack_from('<I',disk,36)[0];data=(reserved+2*fat)*512
        root=data
        def entry(index,slot,body,attr=0x20):
            pos=root+index*32;cluster=700+index*4;disk[pos:pos+32]=bytes(32);disk[pos:pos+11]=f'RPT{slot:05d}TXT'.encode();disk[pos+11]=attr
            struct.pack_into('<H',disk,pos+26,cluster);struct.pack_into('<I',disk,pos+28,len(body));start=data+(cluster-2)*512;disk[start:start+len(body)]=body
            count=max(1,(len(body)+511)//512)
            for n in range(count):
                for copy in range(2):struct.pack_into('<I',disk,(reserved+copy*fat)*512+(cluster+n)*4,0xfffffff if n==count-1 else cluster+n+1)
        if mode!='empty':
            for slot in range(128 if mode=='max' else 3):
                # 128 entries use a multi-cluster root; the ordinary fixture is 1 cluster.
                if mode=='max':break
                body=reference if slot!=2 else reference.replace(b'check_result=PASS',b'check_result=TEST_FAIL').replace(b'passed=2/2',b'passed=1/2').replace(b'b_result=PASS',b'b_result=TEST_FAIL')
                if slot==2 and mode=='invalid_size':body=b'X'*1024
                if slot==2 and mode=='bad_format':body=b'BAD\r\n'
                entry(2+slot,slot,body,0x10 if slot==2 and mode=='directory' else 0x20)
        if mode=='max':
            # Root chain 2 -> 600..607, entries occupy these clusters; report bodies share read-only payload.
            clusters=[2]+list(range(600,608))
            for i,cluster in enumerate(clusters):
                for copy in range(2):struct.pack_into('<I',disk,(reserved+copy*fat)*512+cluster*4,clusters[i+1] if i+1<len(clusters) else 0xfffffff)
                if i:disk[data+(cluster-2)*512:data+(cluster-1)*512]=bytes(512)
            entry(2,0,reference)
            for slot in range(128):
                index=2+slot;pos=data+(clusters[index//16]-2)*512+(index%16)*32
                disk[pos:pos+32]=bytes(32);disk[pos:pos+11]=f'RPT{slot:05d}TXT'.encode();disk[pos+11]=0x20;struct.pack_into('<H',disk,pos+26,708);struct.pack_into('<I',disk,pos+28,len(reference))
        p=b/('list-'+mode+'.img');p.write_bytes(disk);before=bytes(disk)
        run([str(exe),str(p),mode],'list-io-'+mode)
        if mode=='changed':struct.pack_into('<I',disk,root+4*32+28,1)
        if mode=='removed':disk[root+4*32]=0xE5
        assert p.read_bytes()==bytes(disk),(mode,'unexpected media modification')
    records.append({'suite':'list-selected-runtime-FatFs','cases':15});print('real FatFs IO PASS',flush=True)
if group in ('all','ui'):
    base=ast.parse((r/'tools/test-screen-report-save-ui.py').read_text(encoding='utf-8-sig'))
    loop=next(n for n in base.body if isinstance(n,ast.For) and isinstance(n.iter,ast.List) and all(isinstance(x,ast.Constant) and isinstance(x.value,str) for x in n.iter.elts))
    cases=[x for x in ast.literal_eval(loop.iter) if not x.startswith('tools_') and x not in ['save_history_only','save_after_history']]
    cases+=['tools_back','tools_file_path','browser_normal','browser_empty','browser_failure','browser_invalid','browser_max','browser_submit_fail','browser_external','browser_reinit','browser_scan_back','browser_back_queued','browser_back_running','browser_read_fail','browser_cycles']
    objs=[];ui_flags=[*flags,'-DLV_CONF_INCLUDE_SIMPLE=1','-DATE_NATIVE_PANEL_TEST=1',*includes('tests/native/ui_mock')]
    for i,p in enumerate(sorted((r/'ThirdParty/LVGL/src').rglob('*.c'))):
        obj=b/f'lv_{i}.o';run([gcc,*ui_flags,'-w','-c',str(p),'-o',str(obj)],'compile-lv-'+str(i));objs.append(str(obj))
    for name,p in [('panel','App/Src/app_panel_report_list_const64.c'),('guard',guard),('test','tests/native/test_report_list_ui.c')]:
        obj=b/(name+'.o');run([gcc,*ui_flags,'-c',str(r/p),'-o',str(obj)],'compile-ui-'+name);objs.append(str(obj))
    rsp=b/'link.rsp';rsp.write_text('\n'.join('"'+p.replace('\\','/')+'"' for p in objs),encoding='utf-8');exe=b/'panel.exe';run([gcc,'@'+str(rsp),'-lm','-o',str(exe)],'link-ui')
    for case in cases:
        out=b/case;out.mkdir(exist_ok=True);run([str(exe),case,str(out)],'ui-'+case)
    records.append({'suite':'real-LVGL','cases':len(cases)});print('real LVGL',len(cases),'PASS',flush=True)
(e/('tests-'+group+'.json')).write_text(json.dumps({'board_tested':False,'suites':records},indent=2)+'\n',encoding='utf-8')
print('PASS',group,records,flush=True)

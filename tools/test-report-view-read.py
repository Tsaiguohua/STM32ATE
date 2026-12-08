import shutil,os
"""Real FatFs read-only history tests with an independent board-log reference."""
from pathlib import Path
import hashlib,json,struct,subprocess,zlib
r=Path(__file__).resolve().parents[1];b=r/'tests/native/build/report-view-read';b.mkdir(parents=True,exist_ok=True)
text=(r/'tools/test-tf-make.py').read_text(encoding='utf-8-sig').split('\ncases = [',1)[0]
ns={'__file__':str(r/'tools/test-tf-make.py')};exec(compile(text,'tf-fixture','exec'),ns)
reference=(r/'tests/fixtures/report-v1-reference.txt').read_bytes()
assert len(reference)==457 and zlib.crc32(reference)==0x0B73B034
flags=['-std=c99','-O1','-Wall','-Wextra','-Werror','-DATE_BOARD_ROLE=1','-DATE_HOST_RTOS=1','-DATE_HOST_SWD_DIAGNOSTIC_ONLY=0','-DATE_LONGREAD_CONST64=1']
for n in ['STATUS','GUIDE','BIG_HELP','CATALOG','SELECTED','CHECKS','CHECKS_UI','REPORT','REPORT_VIEW']:flags+=['-DATE_'+n+'_CONST64_CONTROL=1']
for p in ['tests/native/ui_mock','Core/Inc','BSP/Inc','App/Inc','Components/Inc','ThirdParty/FatFs']:flags+=['-I',str(r/p)]
exe=b/'test_read.exe';sources=['App/Src/app_report_read.c','BSP/Src/bsp_tf_diskio.c','Components/Src/crc32_stream.c','ThirdParty/FatFs/ff.c','tests/native/test_report_read.c']
subprocess.run([(os.environ.get('CC') or shutil.which('gcc') or 'gcc'),*flags,*[str(r/p) for p in sources],'-Wl,--wrap=f_read,--wrap=f_close,--wrap=f_stat,--wrap=f_open','-o',str(exe)],check=True)
def fixture(body=reference,*,fat32=False,partition=False,missing=False,slot=0,highest_bad=False,tmp=False,directory=False,no_fs=False):
    disk,_=ns['fixture'](existing=True,fat32=fat32,partition=partition,no_fs=no_fs)
    if no_fs:return disk
    offset=2048*512 if partition else 0;reserved=struct.unpack_from('<H',disk,offset+14)[0]
    fats=struct.unpack_from('<H',disk,offset+22)[0] or struct.unpack_from('<I',disk,offset+36)[0]
    roots=struct.unpack_from('<H',disk,offset+17)[0]*32;data=offset+(reserved+2*fats)*512+roots
    root=data if fat32 else offset+(reserved+2*fats)*512
    def entry(index,number,content,ext='TXT',attr=0x20):
        pos=root+index*32;cluster=700+index*4;disk[pos:pos+32]=bytes(32)
        disk[pos:pos+11]=f'RPT{number:05d}{ext}'.encode();disk[pos+11]=attr
        struct.pack_into('<H',disk,pos+26,cluster);struct.pack_into('<I',disk,pos+28,len(content))
        count=max(1,(len(content)+511)//512);start=data+(cluster-2)*512;disk[start:start+len(content)]=content
        for n in range(count):
            value=(0x0fffffff if fat32 else 0xffff) if n==count-1 else cluster+n+1
            for copy in range(2):struct.pack_into('<I' if fat32 else '<H',disk,offset+(reserved+copy*fats)*512+(cluster+n)*(4 if fat32 else 2),value)
    if not missing:entry(2,slot,body,attr=0x10 if directory else 0x20)
    if highest_bad:entry(3,127,b'BAD\r\n')
    if tmp:entry(3,127,b'INCOMPLETE TEMP','TMP')
    return disk
cases=[('fat16',{},'normal','PASS'),('fat32',{'fat32':True},'normal','PASS'),('mbr',{'fat32':True,'partition':True},'normal','PASS'),
 ('highest',{'slot':127},'normal','PASS'),('ignore_tmp',{'tmp':True},'normal','PASS'),('highest_bad',{'highest_bad':True},'normal','stage=REPORT_FORMAT'),
 ('missing',{'missing':True},'normal','stage=NO_REPORT_FILE'),('directory',{'directory':True},'normal','stage=REPORT_IS_DIR'),
 ('empty',{'body':b''},'normal','stage=LENGTH'),('oversize',{'body':b'X'*1024},'normal','stage=LENGTH'),
 ('no_fs',{'no_fs':True},'normal','stage=MOUNT')]
changes={
 'schema':reference.replace(b'REPORT_V1',b'REPORT_V2'),
 'missing_field':reference.replace(b'passed=2/2\r\n',b''),
 'duplicate':reference.replace(b'passed=2/2\r\n',b'passed=2/2\r\npassed=2/2\r\n'),
 'order':reference.replace(b'tf_result=PASS\r\nb_result=PASS',b'b_result=PASS\r\ntf_result=PASS'),
 'lf_only':reference.replace(b'\r\n',b'\n'),
 'no_final_crlf':reference[:-2],
 'nul':reference.replace(b'check_stage=CHECKS_DONE',b'check_stage=CHECKS\0DONE'),
 'nonascii':reference.replace(b'CHECKS_DONE',b'CHECKS\xffDONE'),
 'extra':reference+b'extra=1\r\n',
 'long_value':reference.replace(b'CHECKS_DONE',b'X'*70),
 'overflow':reference.replace(b'save_job_id=2',b'save_job_id=4294967296'),
 'signed':reference.replace(b'save_job_id=2',b'save_job_id=-2'),
 'bad_hex':reference.replace(b'image_crc=EDF71F2F',b'image_crc=XYZ71F2F'),
 'bad_bool':reference.replace(b'source_manual=0',b'source_manual=2'),
 'bad_complete':reference.replace(b'image_complete=1',b'image_complete=2'),
 'bad_passed':reference.replace(b'passed=2/2',b'passed=3/2'),
 'bad_uid':reference.replace(b'0048003A-31335118',b'0048003A_31335118'),
 'bad_name':reference.replace(b'TARGET.BIN',b'../B.BIN'),
 'bad_enum':reference.replace(b'b_result=PASS',b'b_result=BAD_RESULT'),
 'inconsistent_pass':reference.replace(b'passed=2/2',b'passed=1/2'),
 'firmware_long':reference.replace(b'0.12.1-REPORT-C64',b'F'*32)}
for name,body in changes.items():cases.append((name,{'body':body},'normal','stage=REPORT_FORMAT'))
failed=reference.replace(b'check_result=PASS',b'check_result=TEST_FAIL').replace(b'passed=2/2',b'passed=0/2').replace(b'tf_result=PASS',b'tf_result=TEST_FAIL').replace(b'b_result=PASS',b'b_result=NOT_RUN').replace(b'image_complete=1',b'image_complete=0')
cases.append(('saved_failure',{'body':failed},'normal','PASS'))
maximum=reference.replace(b'save_job_id=2',b'save_job_id=4294967295').replace(b'check_job_id=1',b'check_job_id=4294967295')
cases.append(('max_ids',{'body':maximum},'normal','PASS'))
for mode,expected in [('no_card','stage=CARD_INIT'),('wrong_owner','REFUSED'),('blocked','REFUSED'),('pending','REFUSED'),('owner_change','stage=OWNER'),
 ('stat_fail','stage=FIND_REPORT'),('open_fail','stage=OPEN'),('read_fail','stage=REPORT_READ'),('short_read','stage=REPORT_READ'),
 ('close_fail','stage=CLOSE'),('log_start','stage=START_LOG'),('log_body','result=LOG_FAIL'),('log_summary','complete=1'),('budget','stage=BUDGET'),('tick_wrap','PASS')]:
    cases.append((mode,{},mode,expected))
records=[]
for name,kwargs,mode,expected in cases:
    disk=fixture(**kwargs);path=b/(name+'.img');path.write_bytes(disk);before=hashlib.sha256(disk).hexdigest()
    crc=zlib.crc32(kwargs.get('body',reference));slot=kwargs.get('slot',0)
    p=subprocess.run([str(exe),str(path),mode,expected,f'{crc:08X}',str(slot)],capture_output=True,text=True)
    (b/(name+'.log')).write_text(p.stdout+p.stderr,encoding='utf-8');assert p.returncode==0,(name,p.returncode,p.stdout,p.stderr)
    assert hashlib.sha256(path.read_bytes()).hexdigest()==before,name
    records.append({'case':name,'result':'PASS','entire_media_unchanged':True});print(name,'PASS',flush=True)
(b/'result.json').write_text(json.dumps({'actual_FatFs_read_cases':len(records),'board_tested':False,'cases':records},indent=2)+'\n',encoding='utf-8')
print(len(records),'actual read-only FatFs cases PASS; independent 457B/0B73B034 reference matched.')

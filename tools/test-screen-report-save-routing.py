"""RTOS profile models exercise actual sources with a fake kernel, not board scheduling."""
from pathlib import Path
import argparse
import subprocess

parser=argparse.ArgumentParser()
parser.add_argument('--compiler',default='gcc')
args=parser.parse_args()
r=Path(__file__).resolve().parents[1]
b=r/'tests/native/build/screen-report-save-routing';b.mkdir(parents=True,exist_ok=True)
base=[args.compiler,'-std=c99','-Wall','-Wextra','-Werror','-DATE_BOARD_ROLE=1','-DATE_HOST_RTOS=1',
      '-DATE_HOST_SWD_DIAGNOSTIC_ONLY=0','-DATE_LONGREAD_CONST64=1','-DATE_STATUS_CONST64_CONTROL=1','-DATE_GUIDE_CONST64_CONTROL=1','-DATE_BIG_HELP_CONST64_CONTROL=1','-DATE_CATALOG_CONST64_CONTROL=1','-DATE_SELECTED_CONST64_CONTROL=1','-DATE_CHECKS_CONST64_CONTROL=1','-DATE_CHECKS_UI_CONST64_CONTROL=1','-DATE_REPORT_CONST64_CONTROL=1','-DATE_REPORT_VIEW_CONST64_CONTROL=1','-DATE_REPORT_TOOLS_UI_CONST64_CONTROL=1','-DATE_REPORT_SAVE_UI_CONST64_CONTROL=1']
def flags(mock):
    out=base[:]
    for p in [mock,'Core/Inc','BSP/Inc','App/Inc','Components/Inc']:
        out+=['-I',str(r/p)]
    return out
def run_suite(name,mock,sources,cases,fixture=False):
    exe=b/(name+'.exe')
    subprocess.run(flags(mock)+[str(r/p) for p in sources]+['-o',str(exe)],check=True)
    for case in cases:
        cmd=[str(exe)]+([case] if case else [])
        if fixture:cmd+=[str(r/'firmware/target_b-v0.6.0.bin')]
        subprocess.run(cmd,check=True)
    print(f'{name}: {len(cases)} model cases passed.',flush=True)
run_suite('entry','tests/native/mock',
    ['tests/native/test_screen_report_save_entry.c','Components/Src/job_guard_report_view.c'],
    ['normal','queued_f','deploy_dispatch','recover_dispatch','pending_deploy_refuse','deploy_runtime_refuse','vtv_sequence','queued_t','tf_refused','panel_request','refuse_operations','basic_info','runtime_refuse','pending_refuse','read_fail','queued_v','file_priority','tick_wrap','tx_fail','catalog_dispatch','catalog_queued','catalog_pending','checks_dispatch','checks_queued','checks_pending','report_dispatch','report_pending','report_runtime_refuse','history_dispatch','history_pending','history_runtime_refuse'])
run_suite('runtime','tests/native/ui_mock',
    ['Components/Src/job_guard_report_view.c','tests/native/test_screen_report_save_runtime.c'],
    ['checks_normal','checks_tf_fail','checks_b_fail','checks_queue_fail','checks_pending','checks_owner_hint','report_normal','report_fail','report_pending','report_legacy','report_file','report_busy','report_queued','history_normal','history_fail','history_pending','history_legacy','history_file','history_busy','history_queued','ui_read_normal','ui_read_queue_fail','ui_read_pending','bound_no_report','bound_stale_check','bound_stale_view','bound_race','bound_busy','bound_pending','bound_legacy','bound_file','bound_init','bound_failed_checks','bound_queue_fail','bound_normal','bound_wrap'])
for name,remove,add in [('missing_save_ui','-DATE_REPORT_SAVE_UI_CONST64_CONTROL=1',[]),('missing_tools_ui','-DATE_REPORT_TOOLS_UI_CONST64_CONTROL=1',[]),('missing_view','-DATE_REPORT_VIEW_CONST64_CONTROL=1',[]),('missing_report','-DATE_REPORT_CONST64_CONTROL=1',[]),
    ('missing_UI','-DATE_CHECKS_UI_CONST64_CONTROL=1',[]),
    ('missing_checks','-DATE_CHECKS_CONST64_CONTROL=1',[]),
    ('missing_selected','-DATE_SELECTED_CONST64_CONTROL=1',[]),
    ('missing_profile','-DATE_CATALOG_CONST64_CONTROL=1',[]),
    ('missing_status','-DATE_STATUS_CONST64_CONTROL=1',[]),
    ('missing_guide','-DATE_GUIDE_CONST64_CONTROL=1',[]),
    ('missing_big','-DATE_BIG_HELP_CONST64_CONTROL=1',[]),
    ('missing_rtos','-DATE_HOST_RTOS=1',[]),
    ('readonly_mode','-DATE_HOST_SWD_DIAGNOSTIC_ONLY=0',['-DATE_HOST_SWD_DIAGNOSTIC_ONLY=1']),
    ('target_b','-DATE_BOARD_ROLE=1',['-DATE_BOARD_ROLE=2']),
    ('missing_fixed','-DATE_LONGREAD_CONST64=1',[])]:
    command=[x for x in flags('tests/native/mock') if x!=remove]+add+['-fsyntax-only',str(r/'tests/native/test_screen_report_save_entry.c')]
    result=subprocess.run(command,capture_output=True,text=True)
    assert result.returncode!=0 and 'CONST64' in result.stderr,name
    (b/(name+'.txt')).write_text(result.stderr,encoding='utf-8')
    print('STATUS CONST64 guard',name,'PASS (expected rejection).',flush=True)
print('31 entry and 36 runtime models and 15 guards passed; no real scheduler/waveform proof.',flush=True)

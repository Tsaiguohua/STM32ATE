from pathlib import Path
import subprocess,sys,shutil,os
r=Path(__file__).resolve().parents[1];build=r/'tests/native/build/screen-report-save-ui';build.mkdir(parents=True,exist_ok=True)
gcc=(os.environ.get('CC') or shutil.which('gcc') or 'gcc')
includes=[r/'tests/native/ui_mock',r/'Core/Inc',r/'BSP/Inc',r/'App/Inc',r/'Components/Inc',r/'ThirdParty/LVGL']
flags=['-std=c99','-O1','-DLV_CONF_INCLUDE_SIMPLE=1','-DATE_NATIVE_PANEL_TEST=1','-DATE_BOARD_ROLE=1','-DATE_HOST_SWD_DIAGNOSTIC_ONLY=0','-DATE_HOST_RTOS=1','-DATE_LONGREAD_CONST64=1','-DATE_STATUS_CONST64_CONTROL=1','-DATE_GUIDE_CONST64_CONTROL=1','-DATE_BIG_HELP_CONST64_CONTROL=1','-DATE_CATALOG_CONST64_CONTROL=1','-DATE_SELECTED_CONST64_CONTROL=1','-DATE_CHECKS_CONST64_CONTROL=1','-DATE_CHECKS_UI_CONST64_CONTROL=1','-DATE_REPORT_CONST64_CONTROL=1','-DATE_REPORT_VIEW_CONST64_CONTROL=1','-DATE_REPORT_TOOLS_UI_CONST64_CONTROL=1','-DATE_REPORT_SAVE_UI_CONST64_CONTROL=1']
for p in includes:flags+=['-I',str(p)]
def run(args):subprocess.run(args,check=True,timeout=60)
guard=build/'test_job_guard.exe'
run([gcc,*flags,'-Wall','-Wextra','-Werror',str(r/'Components/Src/job_guard_report_view.c'),str(r/'tests/native/test_job_guard.c'),'-o',str(guard)])
run([str(guard)])
objects=[]
for index,p in enumerate(sorted((r/'ThirdParty/LVGL/src').rglob('*.c'))):
 obj=build/f'lv_{index}.o';run([gcc,*flags,'-w','-c',str(p),'-o',str(obj)]);objects.append(str(obj))
for name,source in [('panel','App/Src/app_panel_report_save_ui_const64.c'),('guard','Components/Src/job_guard_report_view.c'),('test','tests/native/test_screen_report_save_ui.c')]:
 obj=build/(name+'.o');run([gcc,*flags,'-Wall','-Wextra','-Werror','-c',str(r/source),'-o',str(obj)]);objects.append(str(obj))
response=build/'link.rsp';response.write_text('\n'.join('"'+p.replace('\\','/')+'"' for p in objects),encoding='utf-8')
exe=build/'test_panel.exe';run([gcc,'@'+str(response),'-lm','-o',str(exe)])
for case in ['normal','init_fail','touch_missing','flush_fail','dma_error','dma_timeout','confirm_guards','stale_poll','reinit','pending','submit_fail','start_log_fail','modal_cycles','jobid_wrap','hidden_actions','pending_notice','deploy_recovery','results','help_idle','help_confirm','help_busy','help_pending','help_results','help_reinit','help_cycles','help_external','help_log_fail','help_log_result','help_hit_area','files_normal','files_pages','files_empty','files_partial_empty','files_failure','files_stale','files_busy_back','files_reinit','files_pending','files_cycles','select_normal','select_alt','select_refused','select_log_fail','select_stale_revision','select_submit_race','select_pending','select_external','select_hidden','select_cycles','checks_pass','checks_tf_fail','checks_b_fail','checks_log_fail','checks_pending','checks_busy_help','checks_stopped','screen_normal','screen_log_fail','screen_submit_fail','screen_modal','screen_busy_repeat','screen_cycles','history_help','tools_back','tools_history','tools_request_log_fail','tools_submit_fail','tools_stale','tools_pending','tools_hidden','tools_file_path','tools_hit_area','tools_back_queued','tools_back_running','tools_failure','tools_log_result','tools_saved_failure','tools_stale_report','tools_external','tools_reinit','tools_cycles','save_unavailable','save_history_only','save_cancel','save_deploy_switch','save_confirm_log_fail','save_help_cancel','save_stale_job','save_pending','save_log_fail','save_submit_fail','save_check_changed','save_normal','save_failed_checks','save_after_history','save_wrap','save_back_queued','save_back_running','save_failure','save_log_result','save_stale_report','save_wrong_check','save_reinit','save_external','save_cycles']:
 output=build/case;output.mkdir(exist_ok=True);run([str(exe),case,str(output)])
print('Job guard and 105 actual-panel/LVGL software scenarios passed. No RTOS scheduler, DMA timing or board hardware is simulated by the rendering test.')

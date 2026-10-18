# エディタ起動時に自動で実行される (Python Editor Script Plugin の仕様)。
# 1) 必要なアセット (テクスチャ・マテリアル・マップ) が無ければ作る
# 2) プロジェクト直下に AutoTest.request があれば、ゲームを自動テストモードで起動してエディタを閉じる
#    (Claude が開発中に動作確認するための仕組み。中身: 1行目=実行ID, 2行目=結果のコピー先フォルダ)
import os
import subprocess
import unreal

_handle = None


def _maybe_run_autotest():
    project_dir = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
    req = os.path.join(project_dir, "AutoTest.request")
    if not os.path.exists(req):
        return False
    with open(req, "r", encoding="utf-8-sig") as f:
        lines = [l.strip() for l in f.read().splitlines() if l.strip()]
    if len(lines) < 2:
        return False
    run_id, out_dir = lines[0], lines[1]
    saved = os.path.join(project_dir, "Saved")
    os.makedirs(saved, exist_ok=True)
    last = os.path.join(saved, "autotest_last_id.txt")
    if os.path.exists(last) and open(last, encoding="utf-8").read().strip() == run_id:
        return False
    with open(last, "w", encoding="utf-8") as f:
        f.write(run_id)

    engine_dir = unreal.Paths.convert_relative_path_to_full(unreal.Paths.engine_dir())
    editor = os.path.normpath(os.path.join(engine_dir, "Binaries", "Win64", "UnrealEditor.exe"))
    uproject = os.path.normpath(os.path.join(project_dir, "JokerInThePack.uproject"))
    out = os.path.join(out_dir, run_id)
    args = [editor, uproject, "-game", "-windowed", "-ResX=1600", "-ResY=900", "-log",
            "-JIPAutoTest", "-JIPOutDir=" + out]
    if len(lines) >= 3:
        args += lines[2].split()  # 3行目: 追加の起動オプション (例: -dpcvars=r.AntiAliasingMethod=1)
    unreal.log("[JIP] launching autotest: %s" % " ".join(args))
    subprocess.Popen(args, close_fds=True)
    return True


def _run_once(delta_seconds):
    global _handle
    if _handle is not None:
        unreal.unregister_slate_post_tick_callback(_handle)
        _handle = None
    # ゲームとして起動したとき (-game) は何もしない
    if " -game" in (" " + unreal.SystemLibrary.get_command_line().lower()):
        return
    try:
        import jip_setup
        jip_setup.setup(force=False)
    except Exception as e:  # noqa: BLE001
        unreal.log_error("[JIP] asset setup failed: %s" % e)
    try:
        if _maybe_run_autotest():
            unreal.SystemLibrary.quit_editor()
    except Exception as e:  # noqa: BLE001
        unreal.log_error("[JIP] autotest launch failed: %s" % e)


_handle = unreal.register_slate_post_tick_callback(_run_once)

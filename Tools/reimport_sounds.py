# UE のコマンドラインから効果音を取り込み直す (元の WAV のほうが新しいものだけ):
#   UnrealEditor-Cmd.exe <uproject> -run=pythonscript -script="<このファイル>" -unattended -nosplash -nullrhi
import os
import sys

import unreal

project = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
sys.path.append(os.path.join(project, "Content", "Python"))
import jip_setup

jip_setup.import_sounds(os.path.join(project, "RawAssets", "Sounds"), False)
unreal.log("[JIP] sounds reimported")

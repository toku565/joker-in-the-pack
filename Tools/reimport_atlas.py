# UE のコマンドラインから T_CardAtlas を取り込み直す:
#   UnrealEditor-Cmd.exe <uproject> -ExecutePythonScript="<このファイル>" -unattended -nosplash -nullrhi
import os
import sys

import unreal

project = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
sys.path.append(os.path.join(project, "Content", "Python"))
import jip_setup

jip_setup.import_texture(os.path.join(project, "RawAssets", "Textures", "T_CardAtlas.png"), "T_CardAtlas", True)
unreal.log("[JIP] T_CardAtlas reimported")

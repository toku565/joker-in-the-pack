# JokerInThePack（Claude 向けメモ）

UE5.8 / C++ の Steam 向けゲーム。このリポジトリが**ソースの正本**（ローカルは `C:\dev\JokerInThePack`、GitHub は `toku565/joker-in-the-pack`）。

## 資料の正本

- 仕様書・引き継ぎメモ・ストア素材の正本は `Z:\01_Primary\01_MainData\97_AI\10_projects\joker-in-the-pack`（NAS）。
- **作業の前に、そこの `AGENTS.md` と `STATUS.md` を読むこと。**
- このリポジトリには、仕様書の写しや大きなストア素材を入れない（ここの `仕様書_v0.1.md` は薄い版）。

## 注意

- UE は日本語を含むパスで失敗することがある。ビルドは ASCII パスのこのフォルダで行う。
- `Binaries`・`Intermediate`・`DerivedDataCache`・`Saved`・`Build` は git に入れない（`.gitignore` 済み）。
- `.uasset`・`.umap`・画像・音声は Git LFS で管理している（`.gitattributes`）。
- `*.vdf`・`steam_appid.txt` と Steam の認証情報はコミットしない。

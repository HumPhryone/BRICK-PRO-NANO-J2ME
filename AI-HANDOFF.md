# BRICK-PRO-NANO-J2ME v0.1.5 — AI 开发交接

## 版本与运行边界

- 独立入口 `Emus/JAVA_NANO`，共享 `Roms/JAVA`；不得覆盖 FreeJ2ME 的 `Emus/JAVA`、应用或存档。
- 上游 nano_j2me v0.6.4，commit `ae0ee8f69cdcb9cdb1fb5ea8e9ebc9a55aea31af`，MIT；Zig 0.15.2，aarch64-linux-gnu.2.17。
- 游戏存档、即时存档、数值搜索记录按 JAR SHA-256 隔离：`Apps/BRICK-PRO-NANO-J2ME/games/<JAR SHA-256>/`。不要把游戏 ROM 或用户存档发布到仓库。
- 实验版本：非 1x 暂时静音；旧 FreeJ2ME RMS 仅经用户确认按当前游戏导入，搜索表不自动迁移；历史候选地址需重新验证。

## 修改位置（main）

| 文件 | 职责 |
| --- | --- |
| `upstream-patched/src/port/libretro/brick_menu.inc` | 实际编译的 L2+R2 菜单、存读档、倍速、数值搜索/筛选/写入/记录 |
| `upstream-patched/src/port/libretro/brick_font.h` | 实际编译的中文 UI 字形 |
| `upstream-patched/src/port/libretro/brick_rms_import.inc` | FreeJ2ME JSON 及早期二进制 RMS 检测、中文身份恢复（精确哈希目录和文件名前缀双校验）、转换、暂存与下次启动备份应用 |
| `upstream-patched/src/port/libretro/nj_port_libretro.c` | Libretro 集成与生命周期 |
| `upstream-patched/src/` | 已适配的完整 C 虚拟机、时钟、状态保存等实现 |
| `nano-v0.1/tf-overlay/Emus/JAVA_NANO/launch.sh` | 原厂入口、ROM hash、独立配置和日志 |
| `nano-v0.1/adapter/test_menu.c` | Host 菜单导航测试（包含 main 的实际菜单源码） |
| `nano-v0.1/adapter/generate_font.py` | Noto Sans SC 字形生成工具，保留 OFL 许可证 |
| `nano-v0.1/adapter/patch_upstream.py` | 历史补丁，用于查阅初次适配实现 |
| `nano-v0.1/build_package.py` | ARM64 ELF 检查及完整安装包 |
| `.github/workflows/build.yml` | main 源码构建和验证 |

**唯一正式编译来源是 `upstream-patched/`。** `nano-v0.1/adapter/brick_menu.inc` 和 `brick_font.h` 仅保留作为历史适配参考。修改 UI 时请编辑实际编译源码，不要仅改历史副本；重新生成字形时同步更新实际编译的 header。不要对已适配源码重复运行 patch_upstream.py。

## 本地复现（Linux）

准备 Zig 0.15.2、CMake、Python 3、GCC，并将 Zig 加入 PATH。

```sh
gcc -std=c99 -I upstream-patched/src/port/libretro nano-v0.1/adapter/test_menu.c -o /tmp/br-menu-test
test_dir=$(mktemp -d)
/tmp/br-menu-test "$test_dir"
gcc -std=c99 nano-v0.1/adapter/test_rms_import.c -o /tmp/br-rms-test
/tmp/br-rms-test "$(mktemp -d)"
bash nano-v0.1/adapter/test_launch.sh
(cd upstream-patched && NJ_ZIG_GLIBC=2.17 bash tools/build_libretro_cores.sh linux-aarch64 --jobs 4)
python3 nano-v0.1/build_package.py upstream-patched
```

GitHub Actions 使用相同流程直接编译当前 main 源码。构建后用 `readelf -h` 和 `readelf --version-info` 确认 AArch64 及 GLIBC 2.17。打包器会验证 ZIP 路径仅在本项目的 Emus 和 Apps 下。

## 发布

当前版本由根目录 VERSION 指定。正式 Release 只上传完整安装包和源码包。

新增槽位预览不改变 `slot-N.njs` 格式：读取 v2 NJLR header、校验边界与 JAR CRC，直接从原存档保存的 front framebuffer 缩小绘制，时间来自文件 mtime。已有槽位需要确认覆盖，默认是，A 按键边沿保证必须松开再按。缩略图只在菜单打开、切换槽位或保存完成时读取。真实读档仍由 VM loader 完整验证 CRC 和兼容性。

字形生成脚本读取实际编译的 brick_menu.inc，写回同目录 brick_font.h；CI 使用 FreeJ2ME 仓库固定 commit 的 Noto Sans SC 文件并校验 SHA-256。参考 adapter 下的旧菜单与旧字体不是正式编译来源。

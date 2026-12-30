# BRICK-PRO-NANO-J2ME

基于 [nano_j2me v0.6.4](https://github.com/lucinhu/nano_j2me/tree/v0.6.4) 的 TrimUI BRICK PRO Java ME 模拟器适配项目。与 [BRICK-PRO-J2ME（FreeJ2ME-Plus）](https://github.com/HumPhryone/BRICK-PRO-J2ME) 独立维护。

## v0.1.5 测试版

> v0.1.5 修复旧版 FreeJ2ME 将中文套件名称和厂商写成问号导致无法导入的问题：同时核对原始套件编码目录与记录文件名里的套件/厂商哈希，提示确认后迁移。保留 v0.1.4 的历史格式支持和退出修复；原版存档只读，覆盖的 NANO 存档备份。详见 [版本说明](RELEASE-v0.1.5.md)。

- 原厂游戏分类独立入口「JAVA游戏测试版」，与 FreeJ2ME 版共享 `Roms/JAVA`，不覆盖其程序或存档。
- L2+R2 呼出中文分块暂停菜单；5 槽即时存档/读档，原存档画面缩略图、保存日期与时间；覆盖已有存档需二次确认（默认是）。
- 0.5x 至 3.0x 共 11 档倍速，方向键左右直接调整。
- 独立数值修改器：搜索、筛选、修改、保存与恢复搜索记录。
- 以 JAR SHA-256 隔离存档，避免中文文件名冲突。

## 下载安装

[下载 v0.1.5（Release）](https://github.com/HumPhryone/BRICK-PRO-NANO-J2ME/releases/tag/v0.1.5)。

- 完整包：`BRICK-PRO-NANO-J2ME-v0.1.5-FULL.zip`；退出游戏后直接解压到 TF 卡根目录，可全新安装或覆盖升级，不删除已有存档。
- 源码包：`BRICK-PRO-NANO-J2ME-v0.1.5-source.zip`；只在电脑上解压。
- Java 游戏 JAR 仍放在 `Roms/JAVA/`，安全弹出 TF 卡后，刷新游戏列表。
- [详细中文安装说明](nano-v0.1/README.zh-CN.md)。

## 开发与 AI 接手

**完整的已适配 C 源码直接位于 main 分支**，不是仅提供补丁。

| 路径 | 内容 |
| --- | --- |
| [upstream-patched/](upstream-patched/) | 实际参与编译的完整适配核心（上游 nano_j2me v0.6.4） |
| [upstream-patched/src/port/libretro/](upstream-patched/src/port/libretro/) | libretro 接口、菜单、字形、存档与倍速集成 |
| [nano-v0.1/tf-overlay/](nano-v0.1/tf-overlay/) | TF 卡文件布局与启动脚本 |
| [nano-v0.1/adapter/](nano-v0.1/adapter/) | 历史适配补丁、字形生成工具、菜单测试 |
| [AI-HANDOFF.md](AI-HANDOFF.md) | 开发交接、修改位置、可复现构建说明 |
| [.github/workflows/build.yml](.github/workflows/build.yml) | ARM64 交叉编译、菜单测试与打包 |

直接修改 main 中 `upstream-patched/` 参与编译的代码，不需要重新克隆上游或者重复打补丁。

## 兼容性与限制

实验版本；Release 构建须通过 ARM64/GLIBC 2.17、槽位预览与覆盖确认、RMS 导入和启动退出配置回归测试以及安装包路径检查，尚未全面真机验证。非 1x 暂时静音；FreeJ2ME RMS 仅按用户确认转换当前游戏，修改记录不兼容、不自动迁移。请备份游戏存档。仓库不包含游戏 ROM。

上游 MIT 许可证及相关第三方许可证随源码保留。

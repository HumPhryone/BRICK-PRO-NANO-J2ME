BRICK PRO 专用独立 NANO J2ME 测试版，基于 nano_j2me v0.6.4。

## v0.1.1 更新内容
- L2+R2 暂停菜单分成游戏控制和数值修改器两个功能区。
- 首页直接进行五槽即时存档/读档和 0.5x–3.0x 共 11 档倍速调节。
- 独立数值修改器页面支持搜索、筛选、写入、保存/读取搜索记录。
- 继续使用按 JAR SHA-256 隔离的游戏存档目录，避免中文 ROM 名称冲突。
- 与 FreeJ2ME 版共用 Roms/JAVA，独立入口「JAVA游戏测试版」；不覆盖旧模拟器或存档。

## 下载
- **v0.1.1-update.zip**：已经装了 NANO v0.1 的用户使用，解压至 TF 卡根目录覆盖。
- **v0.1.1.zip**：全新安装使用，解压至 TF 卡根目录，刷新游戏列表。
- **v0.1.1-source.zip**：适配源码、构建脚本、菜单测试、AI 开发说明，以及已经应用适配补丁的上游 C 源码。
- **SHA256SUMS.txt**：安装包与源码包校验值。

## 源码与修改
完整已适配源码现在位于本独立仓库的 main，见 [AI 开发交接](https://github.com/HumPhryone/BRICK-PRO-NANO-J2ME/blob/main/AI-HANDOFF.md)。安装包与旧仓库 v0.1.1 完全相同，源码包来自本仓库版本标签。上游源码为 [nano_j2me v0.6.4](https://github.com/lucinhu/nano_j2me/tree/v0.6.4)。

构建已通过 ARM64 / GLIBC 2.17 校验、菜单导航测试和 ZIP 路径隔离检查。**实验性版本，尚未完成真机全面验证。** 非 1x 暂时静音；旧 FreeJ2ME 游戏存档及搜索表不自动迁移；历史候选需重新验证。请备份存档。

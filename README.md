# Switch 2 NAND MTP (只读备份工具)

严格只读的 **Nintendo Switch 2 NAND 备份工具**，通过 **USB MTP** 直接流式传输到 Windows PC，**零 SD 卡占用、无需 Zadig 换驱动**，边读边做 **Zstd 压缩 + 全零块跳过 + 硬件 SHA-256 校验**。

灵感与 BIS 枚举/文件挂载方案参考自 [s8n/cheeky-nands](https://github.com/s8n/cheeky-nands) 与 [cheeky-nands#1](https://github.com/s8n/cheeky-nands/issues/1)（`OpenBisFileSystem` 挂载 BIS 28 `PRODINFOF`）。

---

## 核心特性

- **严格只读（Zero NAND Write）**：不包含任何 BIS 写入接口，CI 构建自动用 `aarch64-none-elf-nm` 审计 `bis_engine.o` / `vendor_nand.o` / `nand_mtp_fs.o`，确保零 `fsStorageWrite` / `fsStorageSetSize` / `fsStorageOperateRange` / `fsFileWrite` 调用。
- **零 SD 卡空间占用**：直接通过 USB MTP 流式读到 PC 磁盘（如 `E:\Switch2-NAND-Backup`），无需在 SD 卡留 256 GB 空间。
- **无需 Zadig / WinUSB 驱动**：PC 端直接使用 Windows 原生 **WPD（Windows Portable Devices）** 接口与自定义 MTP Vendor 命令（`0x9901` 枚举 / `0x9902` 分块读取）通信，插入即用。
- **边读边压 + 全零跳过 + 实时校验**：
  - Switch 2 端按块（默认 4 MiB，上限 8 MiB）执行全零检测、硬件 SHA-256 计算、Zstd 流式压缩（不可压缩密文自动退回 Raw 传输，PC 端以零 CPU 开销封装为标准 RFC 8878 Zstd Raw Block，保持输出为标准多帧 `.bin.zst`）。
  - PC 端逐块用官方 `zstd.exe -dc` 实时解压并比对 SHA-256。
- **断点续传（O(1) 追加写）**：使用 `.chunks`（逐块 SHA-256 日志）+ 3 行 `.resume` 标记，中断后 `--resume` 秒级接着传。
- **USB 异常自动软重连**：Bulk-IN 异常或超时后，Switch 2 端自动软重连 `usb:ds` 并在 `/switch/nand-mtp/error.log` 落盘错误现场；PC 端钉死原设备 ID（避免同时插着 Switch 1 与 Switch 2 时连错）自动等待恢复。
- **原生中文界面**：基于线性 Framebuffer + `pl` 系统共享字体 + `freetype2` 渲染，带自定义 NRO 图标。
- **完整支持 `PRODINFOF`（BIS 28）**：按文件级只读挂载导出全部 39 个校准/证书/日志明文文件，并生成 `.sha256` 和 `.tree.txt`。
- **标准 MTP 回退模式**：同时暴露只读虚拟盘 `NAND Raw (只读)`（含 2 GiB 分片 `parts/`）和 `PRODINFOF (BIS 28 只读)`，直接打开"此电脑"也能浏览。

## 真机实测（Switch 2 固件 23.0.1 / kaiHEN）

- 已完整跑通全部可读分区：
  - `00_BootPartition1Root_BOOT0.bin.zst`（原始 `32.00 MiB` → 约 `5.0 MB`）
  - `10_BootPartition2Root_BOOT1.bin.zst`（原始 `32.00 MiB` → 约 `5.0 MB`）
  - `27_CalibrationBinary_PRODINFO.bin.zst`（原始 `3.75 MiB` → 约 `3.9 MB`）
  - `28_CalibrationFile_PRODINFOF/`（39 个文件 / `57.10 KiB`，附 `.sha256` 和 `.tree.txt`）
  - `35_DeviceTreeBlob.bin.zst`（原始 `256.00 KiB` → 约 `233 KB`）
  - `20_UserDataRoot.bin.zst`（原始 `238.00 GiB`，全量 `60,896` 块校验完成；USB 3.0 直连速度约 `70–175 MB/s` 原始吞吐，取决于数据块是否全零）
- `BIS 30/31/33`（User/System/SystemProperPartition）在当前宿主环境下返回 `0x00000e02`（锁定，如实跳过并标注）。

---

## 快速使用

### 1. 下载 Release 产物

从 [Releases](../../releases) 下载：
- `nand-mtp.nro` → 放到 Switch 2 SD 卡 `/switch/nand-mtp/nand-mtp.nro`
- `NandMtpPull-win64.zip` → 解压到 PC 任意目录（已内置官方 `zstd.exe` v1.5.7）

### 2. Switch 2 端

1. 在 kaiHEN 环境下启动 **NAND MTP**（`/switch/nand-mtp/nand-mtp.nro`）。
2. 用 **USB 3.0 数据线将 Switch 2 直连电脑主板原生 USB 3.0 口**（详见下方注意）。

### 3. Windows PC 端（PowerShell / CMD）

```powershell
# 查看分区列表并确认加速模式 (0x9901 OK)
.\NandMtpPull.exe list

# 测速 256 MiB（不落盘）
.\NandMtpPull.exe bench --part 20 --mb 256

# 一键全量只读备份（小分区优先，UserDataRoot 放最后，支持断点续传）
.\NandMtpPull.exe backup --out E:\Switch2-NAND-Backup --resume

# 仅续传 UserDataRoot (BIS 20)
.\NandMtpPull.exe backup --out E:\Switch2-NAND-Backup --parts 20 --resume

# 离线自检（验证 WPD 枚举、Zstd 多帧管道与断点迁移逻辑）
.\NandMtpPull.exe selftest
```

备份完成后，可用内置 `zstd.exe` 做整文件解压完整性复核：

```powershell
.\zstd.exe -t E:\Switch2-NAND-Backup\20_UserDataRoot.bin.zst
```

---

## 重要注意事项

1. **强烈建议直连主板原生 USB 3.0 口**：实测经 **VIA VL817（`VID_2109&PID_0817`）** 等部分第三方 USB 3.0 Hub 跑持续高速 Bulk-IN 时，会高频触发 `Event 1004` / `rc=0x0000748c` 事务错误；改为直连主板 `ROOT_HUB30` 后全程 **0 报错**。
2. **为什么 `UserDataRoot` 压缩后仍然接近已用容量**：`BIS 20` 是底层硬件 **AES-XTS 加密原始镜像**，密文在信息论上不可压缩；只有全零空白扇区会被 Zstd 压缩掉。删除过但未覆零的旧游戏数据在底层仍表现为随机密文，因此实际 `.zst` 体积 ≈ 非零块总和。
3. **关于 `BIS Key` 与恢复说明**：BIS 解密密钥由 SoC 内部硬件熔丝派生，不在 `PRODINFO` / `PRODINFOF` 中。这份原始镜像目前用于**原机灾难救砖底片留档**；尤其 **`00_BOOT0`、`10_BOOT1`、`27_PRODINFO`、`28_PRODINFOF`、`35_DTB`**（合计 < 15 MB）建议多地备份。
4. **切勿拿本工具做任何写入尝试**：本工具从设计到编译审计均为 100% 只读。

---

## 从源码构建

### Switch 2 NRO（使用 `ounce-devkit` Docker 镜像）

```bash
git clone https://github.com/ouncebrew/ounce-devkit.git
git -C ounce-devkit checkout 75cea5538b3a57d8f2ecf53354274cf00a365d20
docker build -t ounce-devkit ounce-devkit
docker run --rm -v "$PWD/switch2:/work" -w /work ounce-devkit make -j$(nproc)
```

### Windows x64 客户端

```powershell
.\pc\build.ps1
```

需要与 `NandMtpPull.exe` 同目录放置 `zstd.exe`（或加入 `PATH`）。

---

## 目录结构

```
switch2/              Switch 2 自制软件源码（libounce + patched libhaze + freetype2/pl 中文 UI）
pc/                   Windows WPD/MTP 客户端（C# .NET Framework 4，无第三方依赖）
.github/workflows/    GitHub Actions 双端编译、只读符号审计与 Release 发布流水线
```

## 致谢

- [s8n/cheeky-nands](https://github.com/s8n/cheeky-nands) 及 Issue #1（`PRODINFOF` 只读挂载思路）
- [sphaira / libhaze](https://github.com/ITotalJustice/sphaira) 与 [ouncemtp](https://github.com/venustrikes/ouncemtp)（Switch 2 `usb:ds` MTP 补丁参考）
- [ouncebrew/ounce-devkit](https://github.com/ouncebrew/ounce-devkit)
- [facebook/zstd](https://github.com/facebook/zstd)

## 许可证

基于 `libhaze`（GPL-2.0），本仓库采用 **GNU General Public License v2.0** 发布，详见 [LICENSE](LICENSE)。

---

## English Summary

**Switch 2 NAND MTP** is a strictly read-only Nintendo Switch 2 NAND backup utility that streams partitions directly to a Windows PC over USB MTP (**zero SD card usage, no Zadig driver required**), featuring on-the-fly Zstd compression, zero-block skipping, per-chunk hardware SHA-256 verification, O(1) resumable checkpoints, automatic USB soft-reconnect, and read-only `PRODINFOF` (BIS 28) file export. Inspired by [s8n/cheeky-nands](https://github.com/s8n/cheeky-nands) and Issue #1.

Verified on retail Switch 2 (FW 23.0.1 / kaiHEN): all openable partitions (`BOOT0`, `BOOT1`, `PRODINFO`, `PRODINFOF`, `DTB`, and full 238 GiB `UserDataRoot`) backed up cleanly over a direct motherboard USB 3.0 port at ~70–175 MB/s raw throughput. CI enforces a read-only `nm` symbol audit on every build.

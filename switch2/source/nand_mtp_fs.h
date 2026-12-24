#pragma once

#include <haze.h>
#include <memory>
#include "bis_engine.h"

// Storage 1: Virtual read-only "NAND Raw" filesystem:
//   /partitions.txt
//   /last_read.sha256
//   /00_BootPartition1Root_BOOT0.bin
//   /10_BootPartition2Root_BOOT1.bin
//   /27_CalibrationBinary_PRODINFO.bin
//   /20_UserDataRoot.bin (64-bit size)
//   /parts/20_UserDataRoot.part000.bin .. part127.bin (2 GiB slices, < 4 GiB)
std::shared_ptr<haze::FileSystemProxyImpl> make_nand_raw_fs(const BisTable* table);

// Storage 2: Direct read-only proxy to OpenBisFileSystem(28 / PRODINFOF).
// Zero SD card usage; returns nullptr if partition 28 did not mount.
std::shared_ptr<haze::FileSystemProxyImpl> make_prodinfof_fs(const BisTable* table);

/** @file
  TB710FU 只读槽位查询 + misc BCB 写入库（单槽 ESP 引导专用）。

  职责：
    1. 在任意 BlockIo 磁盘上定位 GPT（主表 + 备份表），只读枚举带 _a/_b
       后缀的 A/B 分区及活动槽信息，供系统信息页与串口 diag 显示；
    2. 提供 misc 分区 BCB 的 boot-fastboot / bootonce-bootloader 命令写入；
    3. 绝不改写 GPT 分区属性、CRC 或 UFS bBootLunEn（单槽模式下已删除切槽）。

  依据：
    - AOSP hardware/qcom/bootctrl/boot_control.cpp 的 set_active_boot_slot()
      正是改 GPT 分区项属性并重算 CRC，再同时写回主表与备份表；
    - UniXNU-tb710fu 已记录：本机 misc 没有 bootloader_control，
      槽位由 GPT 属性决定，槽 b 连续失败 7 次后 ABL 回槽 a。

  安全边界：
    - 只改 Attributes 的 bit0，不动分区类型/起止 LBA/名称；
    - 写盘前校验两处 CRC，任何不一致直接中止，不写半张表；
    - 默认提供 DryRun，可先只打印将发生的改动。

  版权: SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef TB710FU_BOOT_SLOT_LIB_H_
#define TB710FU_BOOT_SLOT_LIB_H_

#include <Uefi.h>
#include <Protocol/BlockIo.h>
#include <Protocol/DiskIo.h>

#define TB710FU_SLOT_A          0
#define TB710FU_SLOT_B          1
#define TB710FU_SLOT_UNKNOWN    0xFF

typedef struct {
  UINT8     ActiveSlot;        // TB710FU_SLOT_A / _B / _UNKNOWN
  UINT8     SlotCount;         // 通常为 2
  UINTN     AbPartitionCount;  // 找到的 A/B 分区数
  BOOLEAN   HasGpt;            // 该磁盘是否有可解析 GPT
} TB710FU_SLOT_INFO;

/**
  枚举所有整盘 BlockIo，判断哪一块是带 A/B 分区的系统盘，并读取当前活动槽。

  @param[out] Info            槽位信息。
  @param[out] DiskHandle      承载 A/B 分区的磁盘句柄（可为 NULL）。
  @param[out] BlockIo         该磁盘的 BlockIo（可为 NULL）。
  @param[out] DiskIo          该磁盘的 DiskIo（可为 NULL）。

  @retval EFI_SUCCESS         找到 A/B 分区并给出活动槽。
  @retval EFI_NOT_FOUND       没有找到任何带 A/B 分区的 GPT 磁盘。
**/
/**
  判断 UEFI 固件当前位于哪个槽（依据 boot_a/boot_b 分区内容）。

  @param[out] UefiSlot  TB710FU_SLOT_A / TB710FU_SLOT_B。
  @retval EFI_NOT_FOUND 两个槽都未找到 MZ / _FVH 签名。
**/
/**
  写 Android BCB 命令到 misc 分区（offset 0 的 bootloader_message）。

  @param[in] Command       如 "boot-fastboot" / "boot-recovery" / "bootonce-bootloader"。
  @param[in] RecoveryArgs  可空；写入 recovery[768]，如 "recovery\n"。
**/
EFI_STATUS
EFIAPI
Tb710fuBootSlotWriteBcb (
  IN CONST CHAR8  *Command,
  IN CONST CHAR8  *RecoveryArgs OPTIONAL
  );

EFI_STATUS
EFIAPI
Tb710fuSlotDetectUefiSlot (
  OUT UINT8  *UefiSlot
  );

EFI_STATUS
EFIAPI
Tb710fuSlotQuery (
  OUT TB710FU_SLOT_INFO        *Info,
  OUT EFI_HANDLE               *DiskHandle OPTIONAL,
  OUT EFI_BLOCK_IO_PROTOCOL    **BlockIo OPTIONAL,
  OUT EFI_DISK_IO_PROTOCOL     **DiskIo OPTIONAL
  );

/**
  把槽位号转成可打印名称（"A"/"B"/"未知"）。
**/
CONST CHAR16 *
EFIAPI
Tb710fuSlotName (
  IN UINT8 Slot
  );

#endif // TB710FU_BOOT_SLOT_LIB_H_

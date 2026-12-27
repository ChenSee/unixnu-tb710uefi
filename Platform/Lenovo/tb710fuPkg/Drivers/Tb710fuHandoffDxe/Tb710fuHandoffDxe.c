/** @file
  TB710FU ABL handoff diagnostic (read-only, step 1 of UEFI handoff validation).

  Reads the DTB pointer handed over by ABL in x0 and saved by SiliciumPkg SEC
  into gSiliciumEntryArgHobGuid, validates the FDT, and records /chosen bootargs
  and initrd bounds into the UEFI_Log reserved region (0x81CE4000) plus DEBUG.
  Never modifies the DTB or ABL-loaded memory.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/FdtLib.h>
#include <Library/HobLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiDriverEntryPoint.h>
#include <Library/UefiBootServicesTableLib.h>

#define TB_HANDOFF_LOG_ADDR  0x81CE4000ULL
#define TB_ANDROID_LOG_ADDR  0x81CE4100ULL
#define TB_HANDOFF_ARGS_ADDR 0x81CE4200ULL
#define TB_HANDOFF_LOG_SIZE  0x00010000U

STATIC UINT64
FdtBeToU64 (
  CONST VOID  *Data,
  INT32        Length
  )
{
  UINT64  Value = 0;
  UINT32  Index;

  if (Data == NULL || (Length != 4 && Length != 8)) {
    return 0;
  }
  for (Index = 0; Index < (UINT32)Length; Index++) {
    Value = (Value << 8) | ((CONST UINT8 *)Data)[Index];
  }
  return Value;
}

EFI_STATUS
EFIAPI
Tb710fuHandoffDxeEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_HOB_GUID_TYPE  *Hob;
  UINT64              Dtb;
  INT32               Chosen;
  INT32               Len;
  CONST VOID         *Prop;
  UINT64              InitrdStart;
  UINT64              InitrdEnd;
  CHAR8              *Log;
  UINTN               Pos;

  Log = (CHAR8 *)(UINTN)TB_HANDOFF_LOG_ADDR;
  Pos = 0;
  Hob = GetFirstGuidHob (&gSiliciumEntryArgHobGuid);
  if (Hob == NULL) {
    AsciiSPrint (Log, TB_HANDOFF_LOG_SIZE, "TB710FU_HANDOFF: NO_ENTRY_ARG_HOB\n");
    DEBUG ((EFI_D_WARN, "%a", Log));
    return EFI_SUCCESS;
  }

  Dtb = *(UINT64 *)GET_GUID_HOB_DATA (Hob);
  if (Dtb == 0 || FdtCheckHeader ((VOID *)(UINTN)Dtb) != 0) {
    AsciiSPrint (Log, TB_HANDOFF_LOG_SIZE, "TB710FU_HANDOFF: INVALID_FDT 0x%lx\n", Dtb);
    DEBUG ((EFI_D_WARN, "%a", Log));
    return EFI_SUCCESS;
  }

  Chosen = FdtPathOffset ((VOID *)(UINTN)Dtb, "/chosen");
  InitrdStart = 0;
  InitrdEnd = 0;
  Prop = NULL;
  Len = 0;
  if (Chosen >= 0) {
    Prop = FdtGetProp ((VOID *)(UINTN)Dtb, Chosen, "linux,initrd-start", &Len);
    InitrdStart = FdtBeToU64 (Prop, Len);
    Prop = FdtGetProp ((VOID *)(UINTN)Dtb, Chosen, "linux,initrd-end", &Len);
    InitrdEnd = FdtBeToU64 (Prop, Len);
  }

  Prop = NULL;
  Len = 0;
  if (Chosen >= 0) {
    Prop = FdtGetProp ((VOID *)(UINTN)Dtb, Chosen, "bootargs", &Len);
  }
  Pos = (UINTN)AsciiSPrint (
          Log,
          TB_HANDOFF_LOG_SIZE,
          "TB710FU_HANDOFF: FDT=0x%lx SIZE=0x%x CHOSEN=%d INITRD=0x%lx-0x%lx BOOTARGS=",
          Dtb,
          FdtTotalSize ((VOID *)(UINTN)Dtb),
          Chosen,
          InitrdStart,
          InitrdEnd
          );
  if (Prop != NULL && Len > 0 && Pos + (UINTN)Len + 2 < TB_HANDOFF_LOG_SIZE) {
    CopyMem (Log + Pos, Prop, (UINTN)Len);
    Pos += (UINTN)Len;
  }
  Log[Pos++] = '\n';
  Log[Pos] = '\0';

  {
    CONST UINT64  *Args = (CONST UINT64 *)GET_GUID_HOB_DATA (Hob);
    UINTN          HobSize = GET_GUID_HOB_DATA_SIZE (Hob);
    UINT64         Lr = 0;
    CHAR8         *AndLog = (CHAR8 *)(UINTN)TB_ANDROID_LOG_ADDR;
    UINT64        *Handoff = (UINT64 *)(UINTN)TB_HANDOFF_ARGS_ADDR;

    Handoff[0] = 0;
    Handoff[1] = Dtb;
    if (HobSize >= 5 * sizeof (UINT64)) {
      Lr = Args[4];
    }
    if ((Lr >= 0x40000000ULL) && (Lr < 0xF0000000ULL) && ((Lr & 3ULL) == 0)) {
      UINT64        BaseImg = Lr - 4;
      UINT64        ManifestOff = *(CONST UINT64 *)(UINTN)(BaseImg + 0x20);
      UINT64        ManifestSize = *(CONST UINT64 *)(UINTN)(BaseImg + 0x28);
      UINT64        ShimOff = *(CONST UINT64 *)(UINTN)(BaseImg + 0x30);
      CONST UINT8  *Manifest = (CONST UINT8 *)(UINTN)(BaseImg + ManifestOff);

      if ((ManifestSize >= 60) &&
          (Manifest[0] == 'K') && (Manifest[1] == 'P') &&
          (Manifest[2] == 'M') && (Manifest[3] == 'F'))
      {
        UINT32  EntryCount = *(CONST UINT32 *)(UINTN)(Manifest + 8);
        UINTN   EntryPos = 60;
        UINT32  Index;

        for (Index = 0; (Index < EntryCount) && (EntryPos + 56 <= ManifestSize); Index++) {
          UINT64  Off = *(CONST UINT64 *)(UINTN)(Manifest + EntryPos);
          UINT32  Type = *(CONST UINT32 *)(UINTN)(Manifest + EntryPos + 16);
          UINT32  Flags = *(CONST UINT32 *)(UINTN)(Manifest + EntryPos + 20);
          UINT32  NameLen = *(CONST UINT32 *)(UINTN)(Manifest + EntryPos + 52);
          UINT32  Arm64Magic = *(CONST UINT32 *)(UINTN)(BaseImg + Off + 0x38);

          if ((Type == 1) && ((Flags & 1U) != 0) && (Arm64Magic == 0x644D5241U)) {
            Handoff[0] = BaseImg + Off + 4;
            Handoff[2] = BaseImg;
            Handoff[3] = BaseImg + ManifestOff;
            AsciiSPrint (
              AndLog, 0x200,
              "TB710FU_ANDROID: BASE=0x%lx MANIFEST=0x%lx SIZE=0x%x SHIM=0x%lx ENTRY=0x%lx ARM64=0x%x\n",
              BaseImg, BaseImg + ManifestOff, (UINT32)ManifestSize,
              BaseImg + ShimOff, Handoff[0], Arm64Magic);
            break;
          }
          EntryPos += 56 + ((NameLen + 3U) & ~3U);
        }
        if (Handoff[0] == 0) {
          AsciiSPrint (AndLog, 0x200, "TB710FU_ANDROID: NO_BASE_LINUX_ENTRY\n");
        }
      } else {
        AsciiSPrint (AndLog, 0x200, "TB710FU_ANDROID: NO_KPMF_MANIFEST\n");
      }
    } else {
      AsciiSPrint (AndLog, 0x200, "TB710FU_ANDROID: LR_INVALID=0x%lx\n", Lr);
    }
    DEBUG ((EFI_D_WARN, "%a", AndLog));
  }
  DEBUG ((EFI_D_WARN, "%a", Log));
  return EFI_SUCCESS;
}

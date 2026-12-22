#include "gnu-efi/inc/efi.h"
#include "gnu-efi/inc/efiapi.h"
#include "gnu-efi/inc/efidef.h"
#include "gnu-efi/inc/efilib.h"
#include <elf.h>
#include "../kernel/boot/graphics.h"
#include "../kernel/boot/fonts.h"
#include "../kernel/boot/uefi_data.h"
#include "gnu-efi/inc/x86_64/efibind.h"

#ifndef LOG
#define LOG(fmt, ...) AsciiPrint(fmt, __VA_ARGS__)
#endif

#ifndef TRACE
#define TRACE(status) LOG("Status: '%r', Function: '%a', File: '%a', Line: '%d'\r\n", status, __FUNCTION__, __FILE__, __LINE__)
#endif

FrameBuffer frameBuffer;
// Locates the Graphics Output Protocol and copies its mode information
// into the global frameBuffer that is later handed to the kernel.
FrameBuffer* InitializeGOP() {
    EFI_STATUS Status;
    EFI_GUID gopGUID = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
    EFI_GRAPHICS_OUTPUT_PROTOCOL *gop;

    Status = uefi_call_wrapper(BS->LocateProtocol, 3, &gopGUID, NULL, (void**) &gop);
    if (EFI_ERROR(Status)) {
        TRACE(Status);
        return NULL;
    } else {
        Print(L"GOP Located sucessfully!\n\r");
    }
    frameBuffer.baseAddress = (void*) gop->Mode->FrameBufferBase;
    frameBuffer.bufferSize = gop->Mode->FrameBufferSize;
    frameBuffer.width = gop->Mode->Info->HorizontalResolution;
    frameBuffer.height = gop->Mode->Info->VerticalResolution;
    frameBuffer.pixelPerScanLine = gop->Mode->Info->PixelsPerScanLine;

    return &frameBuffer;
}

// Opens Path read-only on the volume that ImageHandle booted from. The
// Directory argument is ignored; the volume root is always resolved.
EFI_FILE* LoadFile(EFI_FILE* Directory, CHAR16* Path, EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE* SystemTable) {
    EFI_FILE* LoadedFile;
    EFI_STATUS Status;

    EFI_LOADED_IMAGE_PROTOCOL* LoadedImage;
    // Find the pointer to the image protocol
    Status = uefi_call_wrapper(BS->HandleProtocol, 3, ImageHandle, &gEfiLoadedImageProtocolGuid ,(void**) &LoadedImage);
    if (EFI_ERROR(Status)) {
        TRACE(Status);
        return NULL;
    }

    Print(L"Loading Volume to Directory \n\r");
    Directory = LibOpenRoot(LoadedImage->DeviceHandle);
    if (Directory == NULL) {
        Print(L"Cannot Open Root Directory! \n\r");
    }

    // Open selected file path from Directory and return the status
    Status = uefi_call_wrapper(Directory->Open, 5, Directory, &LoadedFile, Path, EFI_FILE_MODE_READ, EFI_FILE_READ_ONLY);
    if (EFI_ERROR(Status)) {
        TRACE(Status);
        return NULL;
    }
    return LoadedFile;
}

// Loads a PSF1 font file, checks its magic and reads the glyph data.
// Returns an allocated PSF1_FONT describing the header and glyphs.
PSF1_FONT* LoadPSF1Font(EFI_FILE* Directory, CHAR16* Path, EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE* SystemTable) {
    EFI_STATUS Status;
    EFI_FILE* fontFile = LoadFile(Directory, Path, ImageHandle, SystemTable);
    if (fontFile == NULL) return NULL;

    PSF1_HEADER* fontHeader;
    Status = uefi_call_wrapper(BS->AllocatePool, 3, EfiLoaderData, sizeof(PSF1_HEADER), (void**)&fontHeader);
    if (EFI_ERROR(Status)) {
        TRACE(Status);
        return NULL;
    }
    UINTN size = sizeof(PSF1_HEADER);
    Status = uefi_call_wrapper(fontFile->Read, 3, fontFile, &size, fontHeader);
    if (EFI_ERROR(Status)) {
        TRACE(Status);
        return NULL;
    }

    if(fontHeader->magic[0] != PSF1_MAGIC0 || fontHeader->magic[1] != PSF1_MAGIC1) {
        return NULL;
    }
    UINTN glyphBufferSize = fontHeader->charsize * 256;
    if (fontHeader->mode == 1) {
        glyphBufferSize = fontHeader->charsize * 512;
    }

    void* glyphBuffer;
    {
        Status = uefi_call_wrapper(fontFile->SetPosition, 2, fontFile, sizeof(PSF1_HEADER));
        if (EFI_ERROR(Status)) {
            TRACE(Status);
            return NULL;
        }
        Status = uefi_call_wrapper(BS->AllocatePool, 3, EfiLoaderData, glyphBufferSize, (void**) &glyphBuffer);
        if (EFI_ERROR(Status)) {
            TRACE(Status);
            return NULL;
        }
        Status = uefi_call_wrapper(fontFile->Read, 3, fontFile, &glyphBufferSize, glyphBuffer);
        if (EFI_ERROR(Status)) {
            TRACE(Status);
            return NULL;
        }
    }

    PSF1_FONT* font;
    Status = uefi_call_wrapper(BS->AllocatePool, 3, EfiLoaderData, sizeof(PSF1_FONT), (void**) &font);
    if (EFI_ERROR(Status)) {
        TRACE(Status);
        return NULL;
    }
    font->psfHeader = fontHeader;
    font->glyphBuffer = glyphBuffer;
    return font;
}

// Compares two byte buffers lexicographically, returning -1, 0 or 1.
int MemCmp(const void* aptr, const void* bptr, size_t n) {
    const unsigned char *a = aptr, *b = bptr;
    for(size_t i=0; i<n; i++) {
        if (a[i] < b[i]) return -1;
        else if (a[i] > b[i]) return 1;
    }
    return 0;
}

// Checks that the header describes a 64-bit, little-endian, current
// x86-64 executable ELF image.
BOOLEAN IsElfFHeader(Elf64_Ehdr header) {
    return MemCmp(&header.e_ident[EI_MAG0], ELFMAG, SELFMAG) == 0
        && header.e_ident[EI_CLASS] == ELFCLASS64
        && header.e_ident[EI_DATA] == ELFDATA2LSB
        && header.e_type == ET_EXEC
        && header.e_machine == EM_X86_64
        && header.e_version == EV_CURRENT;
}


// Seeks to the ELF program header table and reads it into a pool
// allocation sized from the ELF header.
Elf64_Phdr* ReadElfProgramHeader(EFI_FILE *kernel, Elf64_Ehdr* header) {
    Elf64_Phdr* phdrs;
    EFI_STATUS Status;
    Status = uefi_call_wrapper(kernel->SetPosition, 2, kernel, header->e_phoff);
    if (EFI_ERROR(Status)) {
        TRACE(Status);
        return NULL;
    }
    UINTN size = header->e_phnum * header->e_phentsize;
    Status = uefi_call_wrapper(BS->AllocatePool, 3, EfiLoaderData, size, (void**)&phdrs);
    if (EFI_ERROR(Status)) {
        TRACE(Status);
        return NULL;
    }
    Status = uefi_call_wrapper(kernel->Read, 3, kernel, &size, phdrs);
    if (EFI_ERROR(Status)) {
        TRACE(Status);
        return NULL;
    }
    return phdrs;

}

// Compares the first lenght bytes of two strings and returns 1 only
// when every byte matches.
UINTN Strcmp(CHAR8 *a, CHAR8 *b, UINTN lenght) {
    for (UINTN i = 0; i < lenght; i++) {
        if (*(a + i) != *(b + i)) return 0;
    }
    return 1;
}

static UEFIBootData g_bootData;

// Finds the ACPI RSDP in the firmware configuration tables. Prefers ACPI 2.0+, falls back to 1.0.
static void* FindRSDP(EFI_SYSTEM_TABLE* st) {
    EFI_GUID acpi2 = ACPI_20_TABLE_GUID;
    EFI_GUID acpi1 = ACPI_TABLE_GUID;
    void* fallback = NULL;

    for (UINTN i = 0; i < st->NumberOfTableEntries; i++) {
        EFI_CONFIGURATION_TABLE* t = &st->ConfigurationTable[i];
        if (!Strcmp((CHAR8*) "RSD PTR ", (CHAR8*) t->VendorTable, 8)) continue;

        if (CompareMem(&t->VendorGuid, &acpi2, sizeof(EFI_GUID)) == 0) return t->VendorTable;
        if (CompareMem(&t->VendorGuid, &acpi1, sizeof(EFI_GUID)) == 0) fallback = t->VendorTable;
    }
    return fallback;
}

static void* LoadWholeFile(CHAR16* Path, EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE* SystemTable, UINT64* SizeOut) {
    *SizeOut = 0;
    EFI_FILE* file = LoadFile(NULL, Path, ImageHandle, SystemTable);
    if (file == NULL) return NULL;
    EFI_FILE_INFO* info = LibFileInfo(file);
    if (info == NULL) return NULL;
    UINTN size = (UINTN) info->FileSize;
    FreePool(info);

    void* buffer = NULL;
    EFI_STATUS Status = uefi_call_wrapper(BS->AllocatePool, 3, EfiLoaderData, size, &buffer);
    if (EFI_ERROR(Status)) { TRACE(Status); return NULL; }
    Status = uefi_call_wrapper(file->Read, 3, file, &size, buffer);
    if (EFI_ERROR(Status)) { TRACE(Status); return NULL; }
    *SizeOut = size;
    return buffer;
}

// UEFI entry point: loads the kernel ELF at its physical addresses,
// sets up the framebuffer, font and boot data, then exits boot services
// and jumps to the kernel entry point.
EFI_STATUS efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE* SystemTable) {
    EFI_STATUS Status;
    InitializeLib(ImageHandle, SystemTable);
    Print(L"Bootloader Started!\n\r");

    // ---------------------------------------------------------------- kernel file + ELF header
    EFI_FILE* kernel = LoadFile(NULL, L"gonj.elf", ImageHandle, SystemTable);
    if (kernel == NULL) {
        Print(L"Could not load kernel\n\r");
        return EFI_NOT_FOUND;
    }
    Print(L"Kernel File Loaded Successfuly\n\r");

    Elf64_Ehdr header;
    UINTN size = sizeof(header);
    Status = uefi_call_wrapper(kernel->Read, 3, kernel, &size, &header);
    if (EFI_ERROR(Status) || size != sizeof(header)) {
        Print(L"Can not read the ELF header: %r\n\r", Status);
        return EFI_ERROR(Status) ? Status : EFI_LOAD_ERROR;
    }
    if (!IsElfFHeader(header)) {
        Print(L"kernel format is bad\n\r");
        return EFI_LOAD_ERROR;
    }
    Print(L"kernel header successfully verified\n\r");
    // ---------------------------------------------------------------- load Bundle program
    UINT64 bundleSize = 0;
    void* bundle = LoadWholeFile(L"bundle.bin", ImageHandle, SystemTable, &bundleSize);
    if (bundle == NULL) Print(L"Warning: bundle.bin not found, no user programs\n\r");
    // ---------------------------------------------------------------- load program segments
    Elf64_Phdr* phdrs = ReadElfProgramHeader(kernel, &header);
    if (phdrs == NULL) {
        Print(L"Can not read the ELF program headers!\n\r");
        return EFI_LOAD_ERROR;
    }

    for (UINT16 i = 0; i < header.e_phnum; i++) {
        Elf64_Phdr* phdr = (Elf64_Phdr*)((UINT8*) phdrs + (UINTN) i * header.e_phentsize);
        if (phdr->p_type != PT_LOAD) continue;

        EFI_PHYSICAL_ADDRESS base = phdr->p_paddr & ~(EFI_PHYSICAL_ADDRESS)(EFI_PAGE_SIZE - 1);
        UINTN pages = (phdr->p_paddr + phdr->p_memsz - base + EFI_PAGE_SIZE - 1) / EFI_PAGE_SIZE;

        Status = uefi_call_wrapper(BS->AllocatePages, 4, AllocateAddress, EfiLoaderData, pages, &base);
        if (EFI_ERROR(Status)) {
            Print(L"AllocatePages failed for segment %d: %r\n\r", (int) i, Status);
            return Status;
        }

        Status = uefi_call_wrapper(kernel->SetPosition, 2, kernel, phdr->p_offset);
        if (EFI_ERROR(Status)) { TRACE(Status); return Status; }

        UINTN fileSize = phdr->p_filesz;
        Status = uefi_call_wrapper(kernel->Read, 3, kernel, &fileSize, (void*) phdr->p_paddr);
        if (EFI_ERROR(Status) || fileSize != phdr->p_filesz) {
            Print(L"Reading segment %d failed: %r\n\r", (int) i, Status);
            return EFI_ERROR(Status) ? Status : EFI_LOAD_ERROR;
        }

        // zero the .bss part of the segment
        if (phdr->p_memsz > phdr->p_filesz) {
            uefi_call_wrapper(BS->SetMem, 3,
                              (void*)(phdr->p_paddr + phdr->p_filesz),
                              (UINTN)(phdr->p_memsz - phdr->p_filesz), 0);
        }
    }
    Print(L"Kernel Executables Loaded into memory!\n\r");

    // ---------------------------------------------------------------- framebuffer + font
    FrameBuffer* fb = InitializeGOP();
    if (fb == NULL) {
        Print(L"No graphics output available\n\r");
        return EFI_UNSUPPORTED;
    }

    PSF1_FONT* font = LoadPSF1Font(NULL, L"cp850-8x16.psf", ImageHandle, SystemTable);
    if (font == NULL) {
        Print(L"Font not found!\n\r");                // the kernel needs it, so this is fatal
        return EFI_NOT_FOUND;
    }
    Print(L"Font Found: char size = %d\n\r", font->psfHeader->charsize);

    // ---------------------------------------------------------------- boot data (everything except the map)
    void* rsdp = FindRSDP(SystemTable);
    if (rsdp == NULL) Print(L"Warning: RSDP not found\n\r");

    UEFIBootData* uefiBootData = &g_bootData;
    uefiBootData->frameBuffer = fb;
    uefiBootData->consoleFont = font;
    uefiBootData->rsdp        = (RSDP2*) rsdp;

    void (*KernelStart)(UEFIBootData*) =
        (__attribute__((sysv_abi)) void (*)(UEFIBootData*)) header.e_entry;

    // ---------------------------------------------------------------- memory map + ExitBootServices
    // No Print() or allocation between LibMemoryMap and ExitBootServices: it would invalidate mapKey.
    UINTN noEntries, mapKey, descriptorSize;
    UINT32 descriptorVersion;
    EFI_MEMORY_DESCRIPTOR* map = NULL;

    for (;;) {
        map = LibMemoryMap(&noEntries, &mapKey, &descriptorSize, &descriptorVersion);
        if (map == NULL) {
            Print(L"Memory map failed!\n\r");
            return EFI_ABORTED;
        }

        Status = uefi_call_wrapper(BS->ExitBootServices, 2, ImageHandle, mapKey);
        if (Status == EFI_SUCCESS) break;
        if (Status != EFI_INVALID_PARAMETER) return Status;      // anything else: give up
        // EFI_INVALID_PARAMETER = map changed under us: fetch a new one and retry
    }

    // Boot services are gone: only plain memory writes from here on.
    uefiBootData->mMap         = (EFIMemoryDescriptor*) map;
    uefiBootData->mMapSize     = noEntries * descriptorSize;
    uefiBootData->mMapDescSize = descriptorSize;
    uefiBootData->mMapEntries  = noEntries;
    uefiBootData->bundleBase   = (void*) bundle;
    uefiBootData->bundleSize   = bundleSize;

    KernelStart(uefiBootData);
    return EFI_SUCCESS;
}

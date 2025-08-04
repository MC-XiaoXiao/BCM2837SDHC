//
//  BCM2837SDHCBlockStorageDevice.cpp
//  BCM2837SDHC
//
//  Created by 小小 on 16.3.25.
//

#include <IOKit/IOLib.h>

#include "BCM2837SDHCBlockStorageDevice.hpp"
#include "BCM2837SDHCSlot.hpp"

#undef super
#define super IOBlockStorageDevice

OSDefineMetaClassAndStructors(BCM2837SDHCBlockStorageDevice, super);

bool BCM2837SDHCBlockStorageDevice::start(IOService* provider)
{
    if (!super::start(provider))
        return false;

    _slot = OSDynamicCast(BCM2837SDHCSlot, provider);
    IOLog("BCM2837SDHCBlockStorageDevice::start\n");

    if (!_slot->open(this)) {
        return false;
    }

    registerService();

    return true;
}

IOReturn BCM2837SDHCBlockStorageDevice::doEjectMedia()
{
    return kIOReturnUnsupported;
}

IOReturn BCM2837SDHCBlockStorageDevice::doFormatMedia(UInt64 byteCapacity)
{
    return kIOReturnUnsupported;
}

UInt32 BCM2837SDHCBlockStorageDevice::doGetFormatCapacities(UInt64* capacities, UInt32 capacitiesMaxCount) const
{
    IOLog("BCM2837SDHCBlockStorageDevice::doGetFormatCapacities\n");
    if (!capacities)
        return 1;

    if (capacitiesMaxCount < 1)
        return 0;

    capacities[0] = _slot->GetCapacity() * _slot->GetBlockSize();

    return 0;
}

IOReturn BCM2837SDHCBlockStorageDevice::doSynchronizeCache()
{
    return kIOReturnSuccess;
}

char* BCM2837SDHCBlockStorageDevice::getVendorString()
{
    return "Generic";
}

char* BCM2837SDHCBlockStorageDevice::getProductString()
{
    return _slot->GetProductName();
}

char* BCM2837SDHCBlockStorageDevice::getRevisionString()
{
    return "1.0";
}

char* BCM2837SDHCBlockStorageDevice::getAdditionalDeviceInfoString()
{
    return NULL;
}

IOReturn BCM2837SDHCBlockStorageDevice::getWriteCacheState(bool* enabled)
{
    return kIOReturnUnsupported;
}

IOReturn BCM2837SDHCBlockStorageDevice::setWriteCacheState(bool enabled)
{
    return kIOReturnUnsupported;
}

IOReturn BCM2837SDHCBlockStorageDevice::reportBlockSize(UInt64* blockSize)
{
    *blockSize = _slot->GetBlockSize();
    return kIOReturnSuccess;
}

IOReturn BCM2837SDHCBlockStorageDevice::reportEjectability(bool* isEjectable)
{
    return kIOReturnSuccess;
}

IOReturn BCM2837SDHCBlockStorageDevice::reportRemovability(bool* isRemovable)
{
    *isRemovable = false;
    return kIOReturnSuccess;
}

IOReturn BCM2837SDHCBlockStorageDevice::reportMaxValidBlock(UInt64* maxBlock)
{
    *maxBlock = _slot->GetCapacity();
    IOLog("BCM2837SDHCBlockStorageDevice::reportMaxValidBlock: 0x%x\n", *maxBlock);
    return kIOReturnSuccess;
}

IOReturn BCM2837SDHCBlockStorageDevice::reportMediaState(bool* mediaPresent, bool* changedState)
{
    *mediaPresent = true;
    *changedState = false;
    IOLog("BCM2837SDHCBlockStorageDevice::reportMediaState\n");
    return kIOReturnSuccess;
}

IOReturn BCM2837SDHCBlockStorageDevice::reportWriteProtection(bool* isWriteProtected)
{
    *isWriteProtected = false;
    return kIOReturnSuccess;
}

IOReturn BCM2837SDHCBlockStorageDevice::doAsyncReadWrite(IOMemoryDescriptor* buffer, UInt64 block, UInt64 nblks,
    IOStorageAttributes* attributes, IOStorageCompletion* completion)
{
    auto map = buffer->map();
    // IOVirtualAddress vmAddr = map->getVirtualAddress();
    // IOLog("Buffer vmaddr at 0x%016llx, phy: 0x%08lx\n", vmAddr, buffer->getPhysicalAddress());
    // map->unmap();
    // map->release();

    bool isRead = buffer->getDirection() == kIODirectionIn && buffer->getDirection() != kIODirectionOut;
    // IOLog("doAsyncReadWrite: block %d, number %d, isRead: %d\n", block, nblks, isRead);

    auto dmaCommand = nblks > 1 ? createDMACommand(buffer, nblks) : nullptr;

    SDData* data = new SDData {
        .block = static_cast<UInt32>(block),
        .blockCount = nblks,
        .read = isRead,
        .dmaCommand = dmaCommand,
        // .bufAddr = vmAddr,
        .buffer = buffer,
        .completion = *completion,
    };

    if (!data) {
        IOLog("Fail to alloc sd data!\n");
        goto error;
    }

    if (isRead) {
        if (_slot->AsyncRead(data)) {
            IOLog("Faild to async read\n");
            goto error;
        }
    } else {
        if (_slot->AsyncWrite(data)) {
            IOLog("Faild to async write\n");
            goto error;
        }
    }

    // SDCommand command = {};

    return kIOReturnSuccess;

error:
    if (dmaCommand) {
        dmaCommand->clearMemoryDescriptor();
        dmaCommand->release();
        dmaCommand = nullptr;
    }
    if (data)
        delete data;

    return kIOReturnError;
}

IODMACommand* BCM2837SDHCBlockStorageDevice::createDMACommand(IOMemoryDescriptor* buffer, UInt64 blocks)
{
    OSNumber* num = OSDynamicCast(OSNumber, _slot->getProperty("IOMaximumSegmentByteCount"));
    UInt32 segSize = num->unsigned32BitValue();
    UInt32 dataSize = blocks * _slot->GetBlockSize();

    IODMACommand::SegmentOptions options = {
        .fStructSize = sizeof(options),
        .fNumAddressBits = 32,
        .fMaxSegmentSize = static_cast<uint64_t>(segSize),
        .fMaxTransferSize = 0,
        .fAlignment = 1,
        .fAlignmentLength = 1,
        .fAlignmentInternalSegments = 0,
    };

    IODMACommand* command = IODMACommand::withSpecification(&IODMACommand::OutputHost32, &options, IODMACommand::kMapped, nullptr, nullptr);
    if (!command) {
        return NULL;
    }

    if ((command->setMemoryDescriptor(buffer, false))) {
        return NULL;
    }

    IOReturn status = command->prepare(0, dataSize, true, true);
    if (status != kIOReturnSuccess) {
        IOLog("Failed to prepare DMA command: %x\n", status);
        command->clearMemoryDescriptor();
        return nullptr;
    }

    return command;
}
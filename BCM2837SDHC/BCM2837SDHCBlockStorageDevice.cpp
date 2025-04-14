//
//  BCM2837SDHCBlockStorageDevice.cpp
//  BCM2837SDHC
//
//  Created by 小小 on 16.3.25.
//

#include <IOKit/IOLib.h>

#include "BCM2837SDHCBlockStorageDevice.hpp"

#undef super
#define super IOBlockStorageDevice

OSDefineMetaClassAndStructors(BCM2837SDHCBlockStorageDevice, super);

bool BCM2837SDHCBlockStorageDevice::start(IOService* provider)
{
    if (!super::start(provider))
        return false;
 
    IOLog("BCM2837SDHCBlockStorageDevice::start\n");
    return true;
}

IOReturn BCM2837SDHCBlockStorageDevice::doEjectMedia()
{
    return kIOReturnUnsupported;
}

IOReturn BCM2837SDHCBlockStorageDevice::doFormatMedia(UInt64 byteCapacity)
{
    return kIOReturnSuccess;
}

UInt32 BCM2837SDHCBlockStorageDevice::doGetFormatCapacities(UInt64* capacities, UInt32 capacitiesMaxCount) const
{
    IOLog("BCM2837SDHCBlockStorageDevice::doGetFormatCapacities\n");
    return 1;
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
    // return _sdhc->sc_fn0->cid.pnm;
    return "";
}

char* BCM2837SDHCBlockStorageDevice::getRevisionString()
{
    return NULL;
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
    // *blockSize = blk_size_;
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
    IOLog("BCM2837SDHCBlockStorageDevice::reportMaxValidBlock\n");
    // *maxBlock = num_blocks_ - 1000;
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
    return kIOReturnSuccess;
}
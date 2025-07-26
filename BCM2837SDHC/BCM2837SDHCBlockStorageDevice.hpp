//
//  BCM2837SDHCBlockStorageDevice.hpp
//  BCM2837SDHC
//
//  Created by 小小 on 16.3.25.
//

#ifndef BCM2837SDHCBlockStorageDevice_hpp
#define BCM2837SDHCBlockStorageDevice_hpp

#include <IOKit/IOService.h>
#include <IOKit/storage/IOBlockStorageDevice.h>

class BCM2837SDHCSlot;

class BCM2837SDHCBlockStorageDevice : public IOBlockStorageDevice {
    OSDeclareDefaultStructors(BCM2837SDHCBlockStorageDevice);

    BCM2837SDHCSlot *_slot;

public:
    bool start(IOService *provider) APPLE_KEXT_OVERRIDE;

    IOReturn doEjectMedia() APPLE_KEXT_OVERRIDE;
    IOReturn doFormatMedia(UInt64 byteCapacity) APPLE_KEXT_OVERRIDE;
    UInt32 doGetFormatCapacities(UInt64* capacities, UInt32 capacitiesMaxCount) const APPLE_KEXT_OVERRIDE;
    IOReturn doSynchronizeCache() APPLE_KEXT_OVERRIDE;
    char* getVendorString() APPLE_KEXT_OVERRIDE;
    char* getProductString() APPLE_KEXT_OVERRIDE;
    char* getRevisionString() APPLE_KEXT_OVERRIDE;
    char* getAdditionalDeviceInfoString() APPLE_KEXT_OVERRIDE;
    IOReturn getWriteCacheState(bool* enabled) APPLE_KEXT_OVERRIDE;
    IOReturn setWriteCacheState(bool enabled) APPLE_KEXT_OVERRIDE;
    IOReturn reportBlockSize(UInt64* blockSize) APPLE_KEXT_OVERRIDE;
    IOReturn reportEjectability(bool* isEjectable) APPLE_KEXT_OVERRIDE;
    IOReturn reportRemovability(bool* isRemovable) APPLE_KEXT_OVERRIDE;
    IOReturn reportMaxValidBlock(UInt64* maxBlock) APPLE_KEXT_OVERRIDE;
    IOReturn reportMediaState(bool* mediaPresent, bool* changedState = 0) APPLE_KEXT_OVERRIDE;
    IOReturn reportWriteProtection(bool* isWriteProtected) APPLE_KEXT_OVERRIDE;
    IOReturn doAsyncReadWrite(IOMemoryDescriptor* buffer, UInt64 block, UInt64 nblks,
        IOStorageAttributes* attributes, IOStorageCompletion* completion) APPLE_KEXT_OVERRIDE;
    
    IODMACommand *prepareDMACommand(IOMemoryDescriptor *buffer, UInt64 blocks);
};

#endif /* BCM2837SDHCBlockStorageDevice_hpp */

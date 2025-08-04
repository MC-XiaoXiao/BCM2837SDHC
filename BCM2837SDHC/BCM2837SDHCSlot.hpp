//
//  BCM2837SDHCSlot.hpp
//  BCM2837SDHC
//
//  Created by 小小 on 16.3.25.
//

#ifndef BCM2837SDHCSlot_hpp
#define BCM2837SDHCSlot_hpp

#include <IOKit/IODMAEventSource.h>
#include <IOKit/IOInterruptEventSource.h>
#include <IOKit/IOService.h>
#include <kern/thread_call.h>

#include "SDCommand.hpp"

#define BUS_ADDR(x) (((x) & 0x00FFFFFF) | 0x7E000000) // BCM2835 DMA bus address

struct bcm2835_dma_cb {
    uint32_t info;
    uint32_t src;
    uint32_t dst;
    uint32_t length;
    uint32_t stride;
    uint32_t next;
    uint32_t pad[2];
};

class BCM2837SDHCSlot : public IOService {
    friend class BCM2837SDHC;

    OSDeclareDefaultStructors(BCM2837SDHCSlot);

private:
    IOService* _parentProvider;
    UInt32 _slotId;
    IOMemoryMap* _memoryMap;
    IOVirtualAddress _ioVAddr;
    thread_call_t _slotThread;

    IOWorkLoop* _workLoop;
    IOInterruptEventSource* _interruptEventSource;

    UInt32 _maxSegs;
    UInt32 _maxBlockSize;
    UInt32 _hcfg;
    UInt32 _pioLimit;

    queue_head_t _cmdQueue = {};
    SDCommand *_currentCmd = nullptr;
    SDData *_data = nullptr;
    bool _needStop = false;

    UInt32 _voltageWindow;
    struct {
        UInt32 manfid;
        char prodName[8];
        UInt8 prv;
        UInt32 serial;
        UInt16 oemid;
        UInt16 year;
        UInt8 hwrev;
        UInt8 fwrev;
        UInt8 month;
    } _sdCID;

    UInt32 _sdRCA;

    struct {
        UInt8 structure;
        UInt8 cmdClass;
        UInt32 cSize;
        UInt32 capacity;
    } _sdCSD;

    bool _useDMA;
    IODMAEventSource* _dmaEventSource;
    IODMACommand* _sdDMACommand;

    bool _dataDone;
    UInt32 _dataBlockCount = 0;
    IOStorageCompletion _completion;

    struct bcm2835_dma_cb* _cb;
    IOPhysicalAddress _cbPhysAddr;
    UInt32 _drainWords = 0;
    UInt32 _drainOffset = 0;
    lck_spin_t* _lock;
    lck_mtx_t* _mutex;

public:
    bool start(IOService* provider) APPLE_KEXT_OVERRIDE;
    void stop(IOService* provider) APPLE_KEXT_OVERRIDE;

    static void ThreadEntry(thread_call_param_t param0, thread_call_param_t param1);
    void HandleInterrupt(OSObject* owner, IOInterruptEventSource* src, int intCount);
    static void DMAComplete(OSObject* owner, IODMAEventSource* dmaES, IODMACommand* dmaCommand, IOReturn status, IOByteCount actualByteCount, AbsoluteTime timeStamp);

    void BeginProvidedServices();
    IOReturn CreateDMACommand();
    IOReturn CheckForMediaPresence(bool* present);
    IOReturn PrepareSlotForNewMedia();
    IOReturn ConfigureCard();
    IOReturn ConfigureSDMedia();
    IOReturn StartDMA();
    IOReturn SendAsyncSDCommand(SDCommand* cmd);
    IOReturn SendSyncSDSommand(SDCommand* cmd);
    IOReturn SendSDCommand(SDCommand *cmd);
    IOReturn WaitForCommand();
    IOReturn WaitForTransfer();
    IOReturn FinishCommand();
    IOReturn CMD0();
    IOReturn CMD2(UInt32 *cid);
    IOReturn CMD3(UInt32 *rca);
    IOReturn CMD6(UInt8 mode, UInt32 group, UInt8 value);
    IOReturn CMD7(UInt32 rca);
    IOReturn CMD8(UInt32 ocr);
    IOReturn CMD9(UInt32 rca, UInt32* csd);
    IOReturn ACMD6(UInt32 busWidth);
    IOReturn AsyncRead(SDData* sdData);
    IOReturn AsyncWrite(SDData *sdData);
    IOReturn CMD12();
    IOReturn CMD17(SDData* sdData);
    IOReturn CMD18(SDData* sdData);
    IOReturn CMD24(SDData* sdData);
    IOReturn CMD25(SDData* sdData);
    IOReturn CMD55(UInt32 rca);
    IOReturn ACMD41(UInt32 hcs, UInt32 switch1V8, UInt32 voltageWindow, UInt32 *ocr);

    void SetTransferIRQs(SDData* data);
    void PrepareData(SDData* data);
    IOReturn StartTransfer(SDData* data);
    void TransferData(bool isRead);

    IOReturn ProcessOCR();
    IOReturn GetCID();
    IOReturn GetRCA();
    IOReturn GetCSD();
    void ParseCIDRegister(UInt32* cid);
    void ParseCSDRegister(UInt32* csd);
    IOReturn SetHighSpeedMode();

    char* GetProductName();
    UInt32 GetBlockSize();
    UInt32 GetCSize();
    UInt32 GetCapacity();

    IOReturn Reset();

    void SetPower(bool power);

    void Write8(UInt32 reg, UInt8 value);
    void Write16(UInt32 reg, UInt16 value);
    void Write32(UInt32 reg, UInt32 value);

    UInt8 Read8(UInt32 reg);
    UInt16 Read16(UInt32 reg);
    UInt32 Read32(UInt32 reg);
};

#endif /* BCM2837SDHCSlot_hpp */

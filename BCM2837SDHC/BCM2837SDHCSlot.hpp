//
//  BCM2837SDHCSlot.hpp
//  BCM2837SDHC
//
//  Created by 小小 on 16.3.25.
//

#ifndef BCM2837SDHCSlot_hpp
#define BCM2837SDHCSlot_hpp

#include <IOKit/IOService.h>
#include <IOKit/IOInterruptEventSource.h>
#include <kern/thread_call.h>

#include "SDCommand.hpp"

class BCM2837SDHCSlot : public IOService {
    friend class BCM2837SDHC;

    OSDeclareDefaultStructors(BCM2837SDHCSlot);
private:
    IOService *_parentProvider;
    UInt32 _slotId;
    IOMemoryMap *_memoryMap;
    IOVirtualAddress _ioVAddr;
    thread_call_t _slotThread;

    IOWorkLoop *_workLoop;
    IOInterruptEventSource *_interruptEventSource;

    UInt32 _maxSegs;
    UInt32 _maxBlockSize;
    UInt32 _hcfg;

    SDCommand _cmd;
    UInt32 _voltageWindow;
    
public:
    bool start(IOService* provider) APPLE_KEXT_OVERRIDE;
    void stop(IOService * provider) APPLE_KEXT_OVERRIDE;

    static void ThreadEntry(thread_call_param_t param0, thread_call_param_t param1);
    static void HandleInterrupt(OSObject* owner, IOInterruptEventSource* src, int intCount);

    void BeginProvidedServices();
    kern_return_t CheckForMediaPresence(bool *present);
    kern_return_t PrepareSlotForNewMedia();
    kern_return_t ConfigureCard();
    kern_return_t ConfigureSDMedia();

    kern_return_t SendSDCommand(SDCommand cmd);
    kern_return_t WaitForCommand();
    kern_return_t CMD0();
    kern_return_t CMD2();
    kern_return_t CMD8(UInt32 ocr);
    kern_return_t CMD55();
    kern_return_t ACMD41(UInt32 hcs, UInt32 switch1V8, UInt32 voltageWindow);

    kern_return_t ProcessOCR();
    kern_return_t GetCIDReponse();
    void ParseCIDRegister(UInt32 *cid);

    kern_return_t Reset();
    kern_return_t AsyncRead();

    void SetPower(bool power);

    void Write8(UInt32 reg, UInt8 value);
    void Write16(UInt32 reg, UInt16 value);
    void Write32(UInt32 reg, UInt32 value);

    UInt8 Read8(UInt32 reg);
    UInt16 Read16(UInt32 reg);
    UInt32 Read32(UInt32 reg);
};

#endif /* BCM2837SDHCSlot_hpp */

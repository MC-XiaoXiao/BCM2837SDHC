//
//  BCM2837SDHCSlot.cpp
//  BCM2837SDHC
//
//  Created by 小小 on 16.3.25.
//

#include <IOKit/IOLib.h>

#include "BCM2837SDHC.hpp"
#include "BCM2837SDHCDefs.h"
#include "BCM2837SDHCSlot.hpp"

#undef super
#define super IOService

OSDefineMetaClassAndStructors(BCM2837SDHCSlot, super)

    bool BCM2837SDHCSlot::start(IOService* provider)
{
    char _location[8];

    if (!super::start(provider))
        return false;

    BCM2837SDHC* sdhc = OSDynamicCast(BCM2837SDHC, provider);
    _parentProvider = sdhc->getProvider();

    _memoryMap = _parentProvider->mapDeviceMemoryWithIndex(0);
    if (_memoryMap) {
        _ioVAddr = _memoryMap->getVirtualAddress();
        IOLog("_ioVAddr: 0x%016x, Ph: 0x%08x\n", _ioVAddr, _memoryMap->getPhysicalAddress());
    } else {
        IOLog("Failed to map sdhost iomem!\n");
        return false;
    }

    setProperty("Slot", _slotId, 1);
    snprintf(_location, 8, "%x", _slotId);
    setLocation(_location);
    setProperty("IOUnit", _slotId);

    _workLoop = IOWorkLoop::workLoop();
    if (_workLoop == nullptr) {
        IOLog("Faild to create workloop!\n");
        return false;
    }

    _hcfg = SDHCFG_BUSY_IRPT_EN;

    _maxSegs = 128;
    _maxBlockSize = 512;

    _slotThread = thread_call_allocate(ThreadEntry, this);
    if (!_slotThread) {

        return false;
    }

    _interruptEventSource = IOInterruptEventSource::interruptEventSource(this,
        &BCM2837SDHCSlot::HandleInterrupt,
        _parentProvider);
    if (_interruptEventSource == nullptr) {
        IOLog("Faild to create interrupt event source!\n");

        if (_slotThread) {
            thread_call_free(_slotThread);
            _slotThread = nullptr;
        }

        return false;
    }

    if (_workLoop->addEventSource(_interruptEventSource) != kIOReturnSuccess) {
        IOLog("Faild to add interrupt event source!\n");
        return false;
    }

    PrepareSlotForNewMedia();
    BeginProvidedServices();
    IOLog("Slot inited\n");

    return true;
}

void BCM2837SDHCSlot::stop(IOService* provider)
{
    super::stop(provider);

    Write32(SDVDD, 0);
}

void BCM2837SDHCSlot::BeginProvidedServices()
{
    bool presented = false;
    if (CheckForMediaPresence(&presented) == kIOReturnSuccess) {
        if (!thread_call_enter(_slotThread) || presented) {
            registerService();
        }
    }
}

kern_return_t BCM2837SDHCSlot::CheckForMediaPresence(bool* presented)
{
    if (presented) {
        *presented = true;

        return kIOReturnSuccess;
    }

    return kIOReturnBadArgument;
}

kern_return_t BCM2837SDHCSlot::PrepareSlotForNewMedia()
{
    if (Reset()) {
    }

    return kIOReturnSuccess;
}

kern_return_t BCM2837SDHCSlot::ConfigureCard()
{
    ConfigureSDMedia();

    return kIOReturnSuccess;
}

kern_return_t BCM2837SDHCSlot::ConfigureSDMedia()
{
    kern_return_t result;
    result = CMD0();
    if (result != kIOReturnSuccess) {
        IOLog("Fail to send cmd0\n");

        return result;
    }

    result = CMD8(0x1AA);
    if (result != kIOReturnSuccess) {
        IOLog("Fail to send CMD8\n");

        return result;
    }

    result = ProcessOCR();
    if (result != kIOReturnSuccess) {
        IOLog("Fail to do ProcessOCR\n");

        return result;
    }

    result = GetCIDReponse();
    if (result != kIOReturnSuccess) {
        IOLog("Fail to send GetCIDReponse\n");

        return result;
    }

    return kIOReturnSuccess;
}

kern_return_t BCM2837SDHCSlot::SendSDCommand(SDCommand cmd)
{
    UInt32 sdhsts;
    UInt32 sdcmd;
    uint32_t timeout = 10000;

    while (Read32(SDCMD) & SDCMD_NEW_FLAG) {
        if (timeout == 0) {
            IOLog("Previous command never completed.\n");
            return kIOReturnBusy;
        }
        timeout--;
        IOSleep(10);
    }

    _cmd = cmd;

    sdhsts = Read32(SDHSTS);
    if (sdhsts & SDHSTS_ERROR_MASK)
        Write32(SDHSTS, sdhsts);

    Write32(SDARG, cmd.argument);

    sdcmd = static_cast<UInt8>(cmd.opcode) & SDCMD_CMD_MASK;

    if (cmd.responseNone) {
        sdcmd |= SDCMD_NO_RESPONSE;
    } else {
        if (cmd.response136)
            sdcmd |= SDCMD_LONG_RESPONSE;
        if (cmd.responseBusy) {
            sdcmd |= SDCMD_BUSYWAIT;
        }
    }

    Write32(SDCMD, sdcmd | SDCMD_NEW_FLAG);

    return kIOReturnSuccess;
}

kern_return_t BCM2837SDHCSlot::WaitForCommand()
{
    UInt32 timeout = 10000;
    UInt32 sdcmd;
    while ((sdcmd = Read32(SDCMD)) & SDCMD_NEW_FLAG) {
        if (timeout == 0) {
            break;
        }
        timeout--;
        IOSleep(10);
    }

    if (sdcmd & SDCMD_NEW_FLAG) {
        IOLog("BCM2837Slot: Command %d never completed\n", _cmd.opcode);
        return kIOReturnBusy;
    } else if (sdcmd & SDCMD_FAIL_FLAG) {
        UInt32 sdhsts = Read32(SDHSTS);

        Write32(SDHSTS, SDHSTS_ERROR_MASK);
        if ((sdhsts & SDHSTS_CRC7_ERROR) && _cmd.opcode == SDCommand::SDCommandCode::SendOpCond) {
            // IOLog("")
        } else {
            if(sdhsts & SDHSTS_CMD_TIME_OUT) {
                IOLog("BCM2837Slot: Command %d timeout\n", _cmd.opcode);
            } else {
                IOLog("BCM2837SDHC: Unexpected command %d error\n", _cmd.opcode);
            }

            UInt32 edm = Read32(SDEDM);
            UInt32 fsm = edm & SDEDM_FSM_MASK;
            if(fsm == SDEDM_FSM_READWAIT || fsm == SDEDM_FSM_WRITEWAIT1)
                Write32(SDEDM, edm | SDEDM_FORCE_DATA_MODE);

            return kIOReturnError;
        }
    }
    
    if (!_cmd.responseNone) {
        if (_cmd.response136) {
            for (int i = 0; i < 4; i++) {
                _cmd.response[3 - i] = Read32(SDRSP0 + i * 4);
            }
        } else {
            _cmd.response[0] = Read32(SDRSP0);
        }
    }

    return kIOReturnSuccess;
}

kern_return_t BCM2837SDHCSlot::CMD0()
{
    kern_return_t result;
    SDCommand command = {
        .opcode = SDCommand::SDCommandCode::GoIdleState,
        .argument = 0,
        .responseNone = true,
    };

    result = SendSDCommand(command);
    if (result == kIOReturnSuccess) {
        result = WaitForCommand();
    }

    return result;
}

kern_return_t BCM2837SDHCSlot::CMD2()
{
    kern_return_t result;
    SDCommand command = {
        .opcode = SDCommand::SDCommandCode::AllSendCid,
        .argument = 0,
        .responseNone = true,
        .responseCRC = true,
        .response136 = false,
    };

    result = SendSDCommand(command);
    if (result == kIOReturnSuccess) {
        result = WaitForCommand();
    }

    return result;
}

kern_return_t BCM2837SDHCSlot::CMD8(UInt32 ocr)
{
    kern_return_t result;
    SDCommand command = {
        .opcode = SDCommand::SDCommandCode::SendIfCond,
        .argument = ocr,
        .responseCRC = true,
        .responseNone = false,
    };

    result = SendSDCommand(command);
    if (result == kIOReturnSuccess) {
        result = WaitForCommand();
    }

    return result;
}

kern_return_t BCM2837SDHCSlot::CMD55()
{
    kern_return_t result;
    SDCommand command = {
        .opcode = SDCommand::SDCommandCode::AppCmd,
        .argument = 0,
        .responseCRC = true,
        .responseNone = false,
    };

    result = SendSDCommand(command);
    if (result == kIOReturnSuccess) {
        result = WaitForCommand();
    }

    return result;
}

kern_return_t BCM2837SDHCSlot::ACMD41(UInt32 hcs, UInt32 switch1V8, UInt32 voltageWindow)
{
    kern_return_t result;
    result = CMD55();
    if(!result) {
        SDCommand command = {
            .opcode = SDCommand::SDCommandCode::AppOpCond,
            .argument = ((hcs & 1) << 30) | ((switch1V8 & 1) << 24) | (voltageWindow & 0xFFFFFF),
            .responseNone = false,
        };
        result = SendSDCommand(command);
        if (result == kIOReturnSuccess) {
            result = WaitForCommand();
        }
    } else {
        IOLog("Fail to send CMD55\n");
    }
    
    return result;
}

kern_return_t BCM2837SDHCSlot::ProcessOCR()
{
    kern_return_t result = kIOReturnSuccess;
    UInt32 ocr;
    if(!_voltageWindow) {
        result = ACMD41(0, 0, 0);
        ocr = _cmd.response[0];
        if(!result) {
            _voltageWindow = ocr & 0xFF8000;
        }
    }

    UInt32 timeout = 0;
    while(timeout < 40) {
        result = ACMD41(1, 0, _voltageWindow);

        ocr = _cmd.response[0];
        _voltageWindow = ocr & 0xFF8000;
        if((ocr >> 31) & 1) {
            break;
        }

        IOSleep(50);
        timeout++;
    }

    if(timeout == 40) {
        result = kIOReturnError;
    }

    return result;
}

kern_return_t BCM2837SDHCSlot::GetCIDReponse()
{
    kern_return_t result = CMD2();
    if(!result) {
        ParseCIDRegister(_cmd.response);
    }

    return result;
}

void BCM2837SDHCSlot::ParseCIDRegister(UInt32 *cid)
{

}

kern_return_t BCM2837SDHCSlot::Reset()
{
    int sdedm_tmp;

    // Power off
    SetPower(false);

    Write32(SDCMD, 0);
    Write32(SDARG, 0);
    Write32(SDTOUT, 0xf00000);
    Write32(SDCDIV, 0);
    Write32(SDHSTS, 0x7f8); /* Write 1s to clear */
    Write32(SDHCFG, 0);
    Write32(SDHBCT, 0);
    Write32(SDHBLC, 0);

    /* Limit fifo usage due to silicon bug */
    sdedm_tmp = Read32(SDEDM);
    sdedm_tmp &= ~((SDEDM_THRESHOLD_MASK << SDEDM_READ_THRESHOLD_SHIFT) | (SDEDM_THRESHOLD_MASK << SDEDM_WRITE_THRESHOLD_SHIFT));
    sdedm_tmp |= (FIFO_READ_THRESHOLD << SDEDM_READ_THRESHOLD_SHIFT) | (FIFO_WRITE_THRESHOLD << SDEDM_WRITE_THRESHOLD_SHIFT);
    Write32(SDEDM, sdedm_tmp);

    // Power on
    IOSleep(10);
    SetPower(true);
    IOSleep(10);

    Write32(SDHCFG, _hcfg);
    Write32(SDCDIV, SDCDIV_MAX_CDIV);

    return kIOReturnSuccess;
}

void BCM2837SDHCSlot::ThreadEntry(thread_call_param_t param0, thread_call_param_t param1)
{
    BCM2837SDHCSlot* slot = (BCM2837SDHCSlot*)param0;
    bool presented = false;

    IOLog("BCM2837SDHCSlot::ThreadEntry\n");

    if (!slot->CheckForMediaPresence(&presented)) {
        if (presented) {
            if (slot->Reset() == kIOReturnSuccess) {
                slot->ConfigureCard();
            }
        }
    }
}

void BCM2837SDHCSlot::HandleInterrupt(OSObject* owner, IOInterruptEventSource* src, int intCount)
{
    kprintf("HandleInterrupt\n");
}

void BCM2837SDHCSlot::SetPower(bool power)
{
    Write32(SDVDD, power ? 1 : 0);
}

void BCM2837SDHCSlot::Write8(UInt32 reg, UInt8 value)
{
    if (_ioVAddr) {
        *(UInt8*)(_ioVAddr + reg) = value;
        OSSynchronizeIO();
    }
}

void BCM2837SDHCSlot::Write16(UInt32 reg, UInt16 value)
{
    if (_ioVAddr) {
        *(UInt16*)(_ioVAddr + reg) = value;
        OSSynchronizeIO();
    }
}

void BCM2837SDHCSlot::Write32(UInt32 reg, UInt32 value)
{
    if (_ioVAddr) {
        *(UInt32*)(_ioVAddr + reg) = value;
        OSSynchronizeIO();
    }
}

UInt8 BCM2837SDHCSlot::Read8(UInt32 reg)
{
    if (_ioVAddr) {
        return *(UInt8*)(_ioVAddr + reg);
    }

    return 0;
}

UInt16 BCM2837SDHCSlot::Read16(UInt32 reg)
{
    if (_ioVAddr) {
        return *(UInt16*)(_ioVAddr + reg);
    }

    return 0;
}

UInt32 BCM2837SDHCSlot::Read32(UInt32 reg)
{
    if (_ioVAddr) {
        return *(UInt32*)(_ioVAddr + reg);
    }

    return 0;
}

//
//  BCM2837SDHCSlot.cpp
//  BCM2837SDHC
//
//  Created by 小小 on 16.3.25.
//

#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOLib.h>

#include "BCM2837SDHC.hpp"
#include "BCM2837SDHCDefs.h"
#include "BCM2837SDHCSlot.hpp"

#define BCM2835_DMA_D_INC 1 << 4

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
        IOLog("_ioVAddr: 0x%016llx, Ph: 0x%08x\n", _ioVAddr, _memoryMap->getPhysicalAddress());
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
    setProperty("IOMaximumSegmentCount", 128, 32);
    _maxBlockSize = 512;
    setProperty("IOMaximumSegmentByteCount", 524288, 32);
    _pioLimit = 1;

    _lock = (lck_spin_t*)IOSimpleLockAlloc();
    if (!_lock) {
        IOLog("Faild to alloc lock!\n");
        return false;
    }

    _mutex = (lck_mtx_t *)IOLockAlloc();
    if (!_mutex) {
        IOLog("Faild to alloc mutex!\n");
        IOSimpleLockFree((IOSimpleLock *)_lock);
        return false;
    }

    _slotThread = thread_call_allocate(ThreadEntry, this);
    if (!_slotThread) {

        return false;
    }

    _interruptEventSource = IOInterruptEventSource::interruptEventSource(this,
        OSMemberFunctionCast(IOInterruptEventSource::Action,
            this, &BCM2837SDHCSlot::HandleInterrupt),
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
    _interruptEventSource->enable();

    _useDMA = false;
    _dmaEventSource = IODMAEventSource::dmaEventSource(this, _parentProvider, &BCM2837SDHCSlot::DMAComplete, NULL, 0);
    if (_dmaEventSource == nullptr) {
        IOLog("Faild to create dma event source\n");
        // if (_slotThread) {
        //     thread_call_free(_slotThread);
        //     _slotThread = nullptr;
        // }

        // return false;
    } else {
        _useDMA = true;
    }

    if (_dmaEventSource) {
        if (_workLoop->addEventSource(_dmaEventSource) != kIOReturnSuccess) {
            IOLog("Faild to add dma event source!\n");
        }
    }

    if (_useDMA) {
        if (CreateDMACommand() != kIOReturnSuccess) {
            IOLog("Failed to create dma command\n");

            thread_call_free(_slotThread);
            _slotThread = nullptr;

            return false;
        }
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
        }
    }
}

IOReturn BCM2837SDHCSlot::CreateDMACommand()
{
    IOReturn result = kIOReturnSuccess;
    IOBufferMemoryDescriptor* memDesc = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(kernel_task, kIOMemoryPhysicallyContiguous | kIODirectionInOut | kIOMapInhibitCache, PAGE_SIZE, 0xfffff000);
    if (!memDesc) {
        IOLog("Faild to create mem desc\n");
        return kIOReturnError;
    }

    if ((result = memDesc->prepare()) != kIOReturnSuccess) {
        return result;
    }

    IOByteCount len;
    IOByteCount offset = 0;
    auto physAddr = memDesc->getPhysicalSegment(offset, &len);
    if (!physAddr || len != PAGE_SIZE) {
        IOLog("Phy addr: 0x%08x, size: %d\n", physAddr, len);

        return kIOReturnError;
    }

    auto memMap = memDesc->map();
    _cb = (struct bcm2835_dma_cb*)memMap->getAddress();

    IODMACommand::SegmentOptions options = {
        .fStructSize = sizeof(options),
        .fNumAddressBits = 32,
        .fMaxSegmentSize = static_cast<uint64_t>(PAGE_SIZE),
        .fMaxTransferSize = 0,
        .fAlignment = 32,
        .fAlignmentLength = 1,
        .fAlignmentInternalSegments = 0,
    };

    _sdDMACommand = IODMACommand::withSpecification(&IODMACommand::OutputHost32, &options, IODMACommand::kMapped, nullptr, nullptr);
    if (!_sdDMACommand) {
        return kIOReturnError;
    }

    if ((result = _sdDMACommand->setMemoryDescriptor(memDesc))) {
        return result;
    }

    return kIOReturnSuccess;
}

IOReturn BCM2837SDHCSlot::CheckForMediaPresence(bool* presented)
{
    if (presented) {
        *presented = true;

        return kIOReturnSuccess;
    }

    return kIOReturnBadArgument;
}

IOReturn BCM2837SDHCSlot::PrepareSlotForNewMedia()
{
    if (Reset()) {
    }

    return kIOReturnSuccess;
}

IOReturn BCM2837SDHCSlot::ConfigureCard()
{
    ConfigureSDMedia();
    registerService();

    return kIOReturnSuccess;
}

IOReturn BCM2837SDHCSlot::ConfigureSDMedia()
{
    IOReturn result;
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

    result = GetCID();
    if (result != kIOReturnSuccess) {
        IOLog("Fail to do GetCIDReponse\n");

        return result;
    }

    result = GetRCA();
    if (result != kIOReturnSuccess) {
        IOLog("Fail to do GetRCA\n");

        return result;
    }

    result = GetCSD();
    if (result != kIOReturnSuccess) {
        IOLog("Fail to do GetCSD\n");

        return result;
    }

    result = CMD7(_sdRCA);
    if (result != kIOReturnSuccess) {
        IOLog("Fail to send CMD7\n");

        return result;
    }

    result = ACMD6(2);
    if (result != kIOReturnSuccess) {
        IOLog("Fail to send ACMD6\n");

        return result;
    }
    setProperty("Bus Width", 4, 8);

    result = SetHighSpeedMode();
    if (result != kIOReturnSuccess) {
        IOLog("Fail to do SetHighSpeedMode\n");

        return result;
    }

    return kIOReturnSuccess;
}

IOReturn BCM2837SDHCSlot::SendSDCommand(SDCommand cmd)
{
    UInt32 sdhsts;
    UInt32 sdcmd;
    uint32_t timeout = 10000;

    if (_useDMA && cmd.data) {
    }

    while (Read32(SDCMD) & SDCMD_NEW_FLAG) {
        if (timeout == 0) {
            IOLog("Previous command never completed.\n");
            return kIOReturnBusy;
        }
        timeout--;
        IOSleep(10);
    }

    _cmd = cmd;

    lck_mtx_lock(_mutex);

    // Clear error flags
    sdhsts = Read32(SDHSTS);
    if (sdhsts & SDHSTS_ERROR_MASK)
        Write32(SDHSTS, sdhsts);

    PrepareData(cmd.data);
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

    if (cmd.data) {
        if (cmd.writeCommand) {
            sdcmd |= SDCMD_WRITE_CMD;
        } else if (cmd.readCommand) {
            sdcmd |= SDCMD_READ_CMD;
        }
    }

    Write32(SDCMD, sdcmd | SDCMD_NEW_FLAG);

    lck_mtx_unlock(_mutex);

    return kIOReturnSuccess;
}

IOReturn BCM2837SDHCSlot::WaitForCommand()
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
            if (sdhsts & SDHSTS_CMD_TIME_OUT) {
                IOLog("BCM2837Slot: Command %d timeout\n", _cmd.opcode);
            } else {
                IOLog("BCM2837SDHC: Unexpected command %d error\n", _cmd.opcode);
            }

            UInt32 edm = Read32(SDEDM);
            UInt32 fsm = edm & SDEDM_FSM_MASK;
            if (fsm == SDEDM_FSM_READWAIT || fsm == SDEDM_FSM_WRITEWAIT1)
                Write32(SDEDM, edm | SDEDM_FORCE_DATA_MODE);

            return kIOReturnError;
        }
    }

    if (!_cmd.responseNone) {
        if (_cmd.response136) {
            for (int i = 0; i < 4; i++) {
                _cmd.response[3 - i] = Read32(SDRSP0 + i * 4);
                IOLog("Resp %d: 0x%x\n", i, _cmd.response[3 - i]);
            }
        } else {
            _cmd.response[0] = Read32(SDRSP0);
            IOLog("Read resp 0x%08x\n", _cmd.response[0]);
        }
    }

    // _sdDMACommand = nullptr;

    return kIOReturnSuccess;
}

IOReturn BCM2837SDHCSlot::CMD0()
{
    IOReturn result;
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

IOReturn BCM2837SDHCSlot::CMD2()
{
    IOReturn result;
    SDCommand command = {
        .opcode = SDCommand::SDCommandCode::AllSendCid,
        .argument = 0,
        .responseNone = false,
        .responseCRC = true,
        .response136 = true,
    };

    result = SendSDCommand(command);
    if (result == kIOReturnSuccess) {
        result = WaitForCommand();
    }

    return result;
}

IOReturn BCM2837SDHCSlot::CMD3(UInt32 rca)
{
    IOReturn result;
    SDCommand command = {
        .opcode = SDCommand::SDCommandCode::SendRelativeAddr,
        .argument = rca << 16,
        .responseNone = false,
        .responseCRC = true,
    };

    result = SendSDCommand(command);
    if (result == kIOReturnSuccess) {
        result = WaitForCommand();
    }

    return result;
}

IOReturn BCM2837SDHCSlot::CMD6(UInt8 mode, UInt32 group, UInt8 value)
{
    IOReturn result;
    UInt32 cmdArgs;

    // IOBufferMemoryDescriptor* memDesc = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(
    //     kernel_task,
    //     kIODirectionPrepareReserved1 | kIODirectionIn,
    //     0x40,
    //     0xFFFFF000
    // );
    // if(!memDesc)
    //     return kIOReturnError;

    // result = memDesc->prepare(kIODirectionIn);
    // if(result)
    //     return result;

    // bzero(memDesc->getBytesNoCopy(), memDesc->getLength());
    // IODMACommand *dmaCmd = IODMACommand::withSpecification(kIODMACommandOutputHost64, 64, 0, IODMACommand::kMapped, 0, 0x80);
    // if(!dmaCmd)
    //     return kIOReturnError;

    // dmaCmd->setMemoryDescriptor(memDesc);
    // dmaCmd->prepare();

    // IODMACommand::Segment64 segment;
    // UInt64 offset = 0;
    // UInt32 numSegments = 1;
    // if(dmaCmd->gen64IOVMSegments(&offset, &segment, &numSegments) != kIOReturnSuccess) {
    //     dmaCmd->complete();
    //     dmaCmd->release();

    //     memDesc->complete();
    //     memDesc->release();

    //     return kIOReturnError;
    // }

    value &= 0xF;
    cmdArgs = mode << 31 | 0x00FFFFFF;
    cmdArgs &= ~(0xF << (group * 4));
    cmdArgs |= value << (group * 4);

    SDCommand command = {
        .opcode = SDCommand::SDCommandCode::Switch,
        .argument = cmdArgs,
        .responseNone = false,
        .responseCRC = true,
    };

    result = SendSDCommand(command);
    if (result == kIOReturnSuccess) {
        result = WaitForCommand();
    }

    return result;
}

IOReturn BCM2837SDHCSlot::CMD7(UInt32 rca)
{
    IOReturn result;
    SDCommand command = {
        .opcode = SDCommand::SDCommandCode::SelectCard,
        .argument = rca << 16,
        .responseNone = false,
        .responseCRC = true,
    };

    result = SendSDCommand(command);
    if (result == kIOReturnSuccess) {
        result = WaitForCommand();
    }

    return result;
}

IOReturn BCM2837SDHCSlot::CMD8(UInt32 ocr)
{
    IOReturn result;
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

IOReturn BCM2837SDHCSlot::CMD9(UInt32 rca)
{
    IOReturn result;
    SDCommand command = {
        .opcode = SDCommand::SDCommandCode::SendCsd,
        .argument = rca << 16,
        .responseNone = false,
        .responseCRC = true,
        .response136 = true,
    };

    result = SendSDCommand(command);
    if (result == kIOReturnSuccess) {
        result = WaitForCommand();
    }

    return result;
}

IOReturn BCM2837SDHCSlot::CMD55(UInt32 rca)
{
    IOReturn result;
    SDCommand command = {
        .opcode = SDCommand::SDCommandCode::AppCmd,
        .argument = rca << 16,
        .responseCRC = true,
        .responseNone = false,
    };

    result = SendSDCommand(command);
    if (result == kIOReturnSuccess) {
        result = WaitForCommand();
    }

    return result;
}

IOReturn BCM2837SDHCSlot::ACMD6(UInt32 busWidth)
{
    IOReturn result;
    result = CMD55(_sdRCA);
    if (!result) {
        SDCommand command = {
            .opcode = SDCommand::SDCommandCode::SetBusWidth,
            .argument = busWidth & 3,
            .responseNone = false,
            .responseCRC = true,
        };
        result = SendSDCommand(command);
        if (result == kIOReturnSuccess) {
            result = WaitForCommand();
        }
    }

    return result;
}

IOReturn BCM2837SDHCSlot::AsyncRead(SDData* sdData)
{
    IOReturn result;

    if (sdData->blockCount > 1) {
        result = CMD18(sdData);
    } else {
        result = CMD17(sdData);
    }

    return result;
}

IOReturn BCM2837SDHCSlot::CMD12()
{
    IOReturn result;
    SDCommand command = {
        .opcode = SDCommand::SDCommandCode::StopTransmission,
        .argument = 0,
        .responseNone = false,
        .responseCRC = false,
        .responseBusy = true,
    };

    result = SendSDCommand(command);
    if (result == kIOReturnSuccess) {
        result = WaitForCommand();
    }

    return result;
}

IOReturn BCM2837SDHCSlot::CMD17(SDData* sdData)
{
    IOReturn result;
    SDCommand command = {
        .opcode = SDCommand::SDCommandCode::ReadSingleBlock,
        .argument = sdData->block,
        .responseNone = false,
        .responseCRC = true,
        .readCommand = true,
        .data = sdData,
    };
    IOLog("CMD17\n");

    result = SendSDCommand(command);
    if (result == kIOReturnSuccess) {
        if (sdData->dmaCommand) {
            result = StartTransfer(sdData);
            if (result != kIOReturnSuccess)
                return result;
        }

        result = WaitForCommand();
    }

    return result;
}

IOReturn BCM2837SDHCSlot::CMD18(SDData* sdData)
{
    IOReturn result;
    SDCommand command = {
        .opcode = SDCommand::SDCommandCode::ReadMultipleBlock,
        .argument = sdData->block,
        .responseNone = false,
        .responseCRC = true,
        .readCommand = true,
        .data = sdData,
    };
    IOLog("CMD18\n");

    result = SendSDCommand(command);
    if (result == kIOReturnSuccess) {
        if (sdData->dmaCommand) {
            result = StartTransfer(sdData);
            if (result != kIOReturnSuccess)
                return result;
        }

        result = WaitForCommand();
    }

    return result;
}

IOReturn BCM2837SDHCSlot::ACMD41(UInt32 hcs, UInt32 switch1V8, UInt32 voltageWindow)
{
    IOReturn result;
    result = CMD55(0);
    if (!result) {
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

void BCM2837SDHCSlot::SetTransferIRQs(SDData* data)
{
    UInt32 all_irqs = SDHCFG_DATA_IRPT_EN | SDHCFG_BLOCK_IRPT_EN | SDHCFG_BUSY_IRPT_EN;

    if (data->dmaCommand) {
        _hcfg = (_hcfg & ~all_irqs) | SDHCFG_BUSY_IRPT_EN;
    } else {
        _hcfg = (_hcfg & ~all_irqs) | SDHCFG_DATA_IRPT_EN | SDHCFG_BUSY_IRPT_EN;
    }

    Write32(SDHCFG, _hcfg);
}

void BCM2837SDHCSlot::PrepareData(SDData* data)
{
    if (!data)
        return;

    SetTransferIRQs(data);

    Write32(SDHBCT, _maxBlockSize);
    Write32(SDHBLC, data->blockCount);
}

IOReturn BCM2837SDHCSlot::StartTransfer(SDData* data)
{
    IOReturn result;
    UInt64 offset = 0;
    UInt32 segmentNum = 1;
    IODMACommand::Segment32 segment;

    if ((result = data->dmaCommand->genIOVMSegments(&offset, &segment, &segmentNum))) {
        return result;
    }

    IOLog("Segment at 0x%08x, num: %d\n", segment.fIOVMAddr, segmentNum);

    // gen control block
    if (data->blockCount * _maxBlockSize > 0x40000000) {
        IOLog("Block size too large: %d\n", data->blockCount * _maxBlockSize);
        return kIOReturnError;
    }
    _cb->src = _memoryMap->getPhysicalAddress() + SDDATA;
    _cb->dst = segment.fIOVMAddr;
    _cb->length = data->blockCount * _maxBlockSize;
    _cb->stride = 0;

    IOLog("CB src: 0x%08x, dst: 0x%08x, length: %d\n", _cb->src, _cb->dst, _cb->length);
    if (data->read)
        if ((result = _dmaEventSource->startDMACommand(_sdDMACommand, kIODirectionIn, _cb->length, 0))) {
            IOLog("Faild to start dma command: %x\n", result);
            return result;
        }

    IOLog("End transfer\n");

    return kIOReturnSuccess;
}

IOReturn BCM2837SDHCSlot::ProcessOCR()
{
    IOReturn result = kIOReturnSuccess;
    UInt32 ocr;
    if (!_voltageWindow) {
        result = ACMD41(0, 0, 0);
        ocr = _cmd.response[0];
        if (!result) {
            _voltageWindow = ocr & 0xFF8000;
        }
    }

    UInt32 timeout = 0;
    while (timeout < 40) {
        result = ACMD41(1, 0, _voltageWindow);

        ocr = _cmd.response[0];
        _voltageWindow = ocr & 0xFF8000;
        if ((ocr >> 31) & 1) {
            break;
        }

        IOSleep(50);
        timeout++;
    }

    if (timeout == 40) {
        result = kIOReturnError;
    }

    return result;
}

IOReturn BCM2837SDHCSlot::GetCID()
{
    IOReturn result = CMD2();
    if (!result) {
        ParseCIDRegister(_cmd.response);
    }

    return result;
}

IOReturn BCM2837SDHCSlot::GetRCA()
{
    IOReturn result = CMD3(0);

    _sdRCA = _cmd.response[0] >> 16 & 0xFFFF;

    return result;
}

IOReturn BCM2837SDHCSlot::GetCSD()
{
    IOReturn result = CMD9(_sdRCA);
    if (!result) {
        ParseCSDRegister(_cmd.response);
    }

    return result;
}

void BCM2837SDHCSlot::ParseCIDRegister(UInt32* cid)
{
    _sdCID.manfid = cid[0] >> 24 & 0xFF;
    _sdCID.oemid = cid[0] >> 8 & 0xFFFF;
    _sdCID.prodName[0] = cid[0] & 0xFF;
    _sdCID.prodName[1] = cid[1] >> 24 & 0xFF;
    _sdCID.prodName[2] = cid[1] >> 16 & 0xFF;
    _sdCID.prodName[3] = cid[1] >> 8 & 0xFF;
    _sdCID.prodName[4] = cid[1] & 0xFF;
    _sdCID.hwrev = cid[2] >> 24 & 0xF;
    _sdCID.fwrev = cid[2] >> 20 & 0xF;
    _sdCID.serial = (cid[2] & 0xFFFFFF) | (cid[3] >> 24 & 0xFF);
    _sdCID.year = cid[3] >> 12 & 0xFF;
    _sdCID.month = cid[3] & 0xF;
    _sdCID.year += 2000;
}

char* BCM2837SDHCSlot::GetProductName()
{
    return _sdCID.prodName;
}

UInt32 BCM2837SDHCSlot::GetBlockSize()
{
    return _maxBlockSize;
}

UInt32 BCM2837SDHCSlot::GetCSize()
{
    return _sdCSD.cSize;
}

UInt32 BCM2837SDHCSlot::GetCapacity()
{
    return _sdCSD.capacity;
}

void BCM2837SDHCSlot::ParseCSDRegister(UInt32* csd)
{
    UInt32 csdStruct;

    csdStruct = csd[0] >> 30 & 3;

    switch (csdStruct) {
    case 0:
        _sdCSD.cmdClass = csd[1] >> 20 & 0xFFF;
        _sdCSD.capacity = ((csd[2] >> 15 & 7) + 1) << ((csd[2] >> 30 & 0xFFF) + 2);
        IOLog("CSD structure version 1, cmdClass: %d, capacity: %d\n", _sdCSD.cmdClass, _sdCSD.capacity);
        break;
    case 1:
        _sdCSD.cmdClass = csd[1] >> 20 & 0xFFF;
        _sdCSD.cSize = csd[2] >> 16 & 0x3FFFFF;
        _sdCSD.capacity = (_sdCSD.cSize + 1) << 10;
        IOLog("CSD structure version 2, cSize: %d, capacity: %d\n", _sdCSD.cSize, _sdCSD.capacity);
        break;
    default:
        IOLog("Unsuppored CSD structure version %d\n", csdStruct);
        break;
    }
}

IOReturn BCM2837SDHCSlot::SetHighSpeedMode()
{
    IOReturn result;

    if (!((_sdCSD.cmdClass >> 10) & 1))
        return kIOReturnSuccess;

    result = CMD6(1, 0, 1);

    return result;
}

IOReturn BCM2837SDHCSlot::Reset()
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

void BCM2837SDHCSlot::TransferData(bool isRead)
{
    UInt32 sdhsts;
    UInt32 sddat;
    UInt32 timeout = 10000;
    UInt32* buf = (UInt32*)(_cmd.data->bufAddr);

    kprintf("BCM2837SDHCSlot::TransferData, isRead: %d, blockCount: %d\n", isRead, _cmd.data->blockCount);
    kprintf("bufAddr: 0x%08llx\n", _cmd.data->bufAddr);
    if (buf == nullptr) {
        kprintf("TransferData: bufAddr is null\n");
        return;
    }

    if (isRead) {
        // for (int i = 0; i < _cmd.data->blockCount; i++) {
        for (int j = 0; j < _maxBlockSize / sizeof(UInt32); j++) {
            sddat = Read32(SDDATA);
            *(buf++) = sddat;
            // kprintf("Read data: 0x%08x\n", sddat);
            // Process the read data as needed
        }
        // }
        _cmd.data->bufAddr += _maxBlockSize;
    } else {
        // Write data logic can be implemented here
    }
}

void BCM2837SDHCSlot::HandleInterrupt(OSObject* owner, IOInterruptEventSource* src, int intCount)
{
    BCM2837SDHCSlot* slot = this;
    UInt32 intmask;
    // kprintf("BCM2837SDHCSlot::HandleInterrupt\n");

    lck_spin_lock(slot->_lock);

    intmask = slot->Read32(SDHSTS);

    slot->Write32(SDHSTS, SDHSTS_BUSY_IRPT | SDHSTS_BLOCK_IRPT | SDHSTS_SDIO_IRPT | SDHSTS_DATA_FLAG);
    if (slot->_cmd.data) {
        UInt64 tmpBlockCount = slot->_cmd.data->blockCount;
        if (slot->_cmd.data->read) {
            kprintf("Read %d blocks\n", slot->_cmd.data->blockCount);
            slot->TransferData(true);
            slot->_cmd.data->blockCount--;
        } else {
            kprintf("Write %d blocks\n", slot->_cmd.data->blockCount);
        }

        // 需要同步
        if ((slot->_cmd.data->blockCount == 0) || (intmask & (SDHSTS_CRC16_ERROR | SDHSTS_FIFO_ERROR)) || (intmask & SDHSTS_REW_TIME_OUT)) {
            // Transfer complete
            slot->_hcfg &= ~(SDHCFG_DATA_IRPT_EN | SDHCFG_BLOCK_IRPT_EN);
            slot->Write32(SDHCFG, slot->_hcfg);

            if (slot->_cmd.data->completion.action) {
                // kprintf("complete at %p\n", slot->_cmd.data->completion.action);
                kprintf("complete data size: %d\n", tmpBlockCount * slot->_maxBlockSize);
                (slot->_cmd.data->completion.action)(slot->_cmd.data->completion.target, slot->_cmd.data->completion.parameter, kIOReturnSuccess, tmpBlockCount * slot->_maxBlockSize);
            } else {
                kprintf("No complete callback provided for data transfer\n");
            }

            delete slot->_cmd.data;
            slot->_cmd.data = nullptr;

            if (slot->_cmd.opcode == SDCommand::SDCommandCode::ReadMultipleBlock || slot->_cmd.opcode == SDCommand::SDCommandCode::WriteMultipleBlock) {
                // CMD12 to stop transmission
                kprintf("CMD12 to stop transmission\n");
                slot->CMD12();
            }
        }
    }

    lck_spin_unlock(slot->_lock);
}

void BCM2837SDHCSlot::DMAComplete(OSObject* owner, IODMAEventSource* dmaES, IODMACommand* dmaCommand, IOReturn status, IOByteCount actualByteCount, AbsoluteTime timeStamp)
{
    kprintf("BCM2837SDHCSlot::DMAComplete\n");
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

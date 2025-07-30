//
//  SDCommand.hpp
//  BCM2837SDHC
//
//  Created by 小小 on 31.3.25.
//

#ifndef SDCommand_hpp
#define SDCommand_hpp

#include <IOKit/IODMACommand.h>
#include <IOKit/storage/IOStorage.h>
#include <IOKit/IOTypes.h>

// struct bcm2835_dma_cb {
//     uint32_t info;
//     uint32_t src;
//     uint32_t dst;
//     uint32_t length;
//     uint32_t stride;
//     uint32_t next;
//     uint32_t pad[2];
// };

struct bcm2835_dma_cb;

struct SDData {
    UInt32 block;
    UInt64 blockCount;
    UInt64 offset = 0;
    bool read;
    IOVirtualAddress bufAddr;
    IOMemoryDescriptor *buffer;
    IODMACommand *dmaCommand;
    IOStorageCompletion completion;
};

struct SDCommand {
    queue_chain_t queueChain;
    enum class SDCommandCode : UInt8 {
        GoIdleState = 0,          // CMD0
        SendOpCond = 1,           // CMD1
        AllSendCid = 2,           // CMD2
        SendRelativeAddr = 3,     // CMD3
        Switch = 6,               // CMD6
        SelectCard = 7,           // CMD7
        SendIfCond = 8,           // CMD8
        SendCsd = 9,              // CMD9
        SendCid = 10,              // CMD10
        ReadSingleBlock = 17,      // CMD17
        ReadMultipleBlock = 18,    // CMD18
        WriteSingleBlock = 24,     // CMD24
        WriteMultipleBlock = 25,   // CMD25
        AppCmd = 55,               // CMD55
        GenCmd = 56,               // CMD56
        SendStatus = 13,           // CMD13
        SetBlockLen = 16,          // CMD16
        StopTransmission = 12,     // CMD12
        SendTuningBlock = 14,      // CMD14
        SdStatus = 15,             // CMD15
        GoInactiveState = 14,      // CMD14
        IoCmd = 48,                // CMD48
        IoRwDirect = 49,           // CMD49
        IoRwExtended = 50,         // CMD50
        EraseWrBlkStart = 32,      // CMD32
        EraseWrBlkEnd = 33,        // CMD33
        Erase = 38,                // CMD38
        EraseGroupStart = 35,      // CMD35
        EraseGroupEnd = 36,        // CMD36
        EraseGroup = 39,           // CMD39
        EraseReset = 30,           // CMD30
        LockUnlock = 12,           // CMD12
        SetBusWidth = 6,           // ACMD6
        AppOpCond = 41,            // ACMD41
        SetWrBlkEraseCount = 42,   // ACMD42
        SendScr = 51,              // ACMD51
        SetClrCardDetect = 74,     // ACMD74
        SdioRwDirect = 49,         // CMD49
        SdioRwExtended = 50        // CMD50
    };

    SDData *data = nullptr;

    IODMACommand* _sdDMACommand;
    struct bcm2835_dma_cb* controlBlock;
    IODMACommand::Segment32 segment;    // 指向目标地址
    SDCommandCode opcode;
    UInt32 argument;
    bool responseNone : 1 = false;
    bool response136 : 1 = false;
    bool responseCRC : 1 = false;
    bool responseBusy : 1 = false;
    bool writeCommand : 1 = false;
    bool readCommand : 1 = false;
    UInt32 response[4];


    IOReturn CreateDMACommand(UInt32 size);
};

// class SDCommand : public IODMACommand
// {
// public:
//     UInt32 arg;
// };

#endif /* SDCommand_hpp */

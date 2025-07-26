//
//  SDCommand.cpp
//  BCM2837SDHC
//
//  Created by 小小 on 31.3.25.
//

#include <IOKit/IOLib.h>
#include <IOKit/IOBufferMemoryDescriptor.h>

#include "SDCommand.hpp"


IOReturn SDCommand::CreateDMACommand(UInt32 size)
{
    IOReturn result = kIOReturnSuccess;
    IOMemoryDescriptor* memDesc = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(kernel_task, kIOMemoryPhysicallyContiguous | kIODirectionInOut | kIOMapInhibitCache, PAGE_SIZE, 0xfffff000);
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
        IOLog("Faild: Phy addr: 0x%08x, size: %d\n", physAddr, len);

        return kIOReturnError;
    }

    auto memMap = memDesc->map();
    controlBlock = (struct bcm2835_dma_cb*)memMap->getAddress();

    IODMACommand::SegmentOptions options = {
        .fStructSize = sizeof(options),
        .fNumAddressBits = 32,
        .fMaxSegmentSize = static_cast<uint64_t>(PAGE_SIZE),
        .fMaxTransferSize = 0,
        .fAlignment = 1,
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

    IODMACommand::Segment32 segment;
    UInt32 segmentCount = 1;
    IOByteCount segmentOffset = 0;
    if ((result = _sdDMACommand->genIOVMSegments(&segmentOffset, &segment, &segmentCount))) {
        return result;
    }

    segment = segment;
    IOLog("Seg vaddr: 0x%08x, length: %d\n", segment.fIOVMAddr, segment.fLength);

    return kIOReturnSuccess;
}
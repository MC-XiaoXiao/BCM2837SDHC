#ifndef BCM2837SDHC_hpp
#define BCM2837SDHC_hpp

#include <IOKit/IOService.h>
#include <IOKit/IOLib.h>

#include "BCM2837GPIOController.hpp"
#include "BCM2837SDHCSlot.hpp"

class BCM2837SDHC : public IOService {
    friend class BCM2837SDHCSlot;

    OSDeclareDefaultStructors(BCM2837SDHC);
private:
    IOService *_provider;
    BCM2837GPIOController* _gpioController;
    BCM2837SDHCSlot *_slot;
    UInt32 _slotCount;
    OSSet *_slots;

public:
    bool start(IOService* provider) APPLE_KEXT_OVERRIDE;

    void enableGPIOs();
    bool enableSDGPIO(const char *keyname);

    BCM2837SDHCSlot *createSlot();
    
};

#endif
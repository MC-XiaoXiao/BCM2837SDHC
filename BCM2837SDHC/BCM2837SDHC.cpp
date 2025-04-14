
#include "BCM2837SDHC.hpp"

#undef super
#define super IOService

OSDefineMetaClassAndStructors(BCM2837SDHC, super);

bool BCM2837SDHC::start(IOService* provider)
{
    if (!super::start(provider))
        return false;

    _provider = provider;

    IOLog("Starting BCM2837SDHC!\n");

    enableGPIOs();
    _slot = createSlot();

    registerService();

    return true;
}

void BCM2837SDHC::enableGPIOs()
{
    // Init gpio
    _gpioController = OSDynamicCast(BCM2837GPIOController, IOService::waitForService(IOService::serviceMatching("BCM2837GPIOController")));
    if (_gpioController)
        IOLog("Find gpio controller\n");
    else {
        IOLog("Not found gpio controller!\n");
        return;
    }

    if (!enableSDGPIO("gpio-sd0_clk") || !enableSDGPIO("gpio-sd0_cmd") || !enableSDGPIO("gpio-sd0_data0") || !enableSDGPIO("gpio-sd0_data1") || !enableSDGPIO("gpio-sd0_data2") || !enableSDGPIO("gpio-sd0_data3")) {
        IOLog("Faild to enable sdcard gpio function!\n");
        return;
    }
}

bool BCM2837SDHC::enableSDGPIO(const char* keyname)
{
    if (!_provider || !_gpioController)
        return false;
    OSData* data = OSDynamicCast(OSData, _provider->getProperty(keyname));
    if (!data) {
        IOLog("Not found gpio key %s\n", keyname);
        return false;
    }

    if (data->getLength() < sizeof(UInt32) * 2) {
        IOLog("BCM2837: SD GPIO dt value size need > 8, now %d\n", data->getLength());
        return false;
    }

    UInt32 pin = ((UInt32*)data->getBytesNoCopy())[0];
    UInt32 fuc = ((UInt32*)data->getBytesNoCopy())[1];

    _gpioController->setGPIOFunction(pin, fuc);

    return true;
}

BCM2837SDHCSlot* BCM2837SDHC::createSlot()
{
    BCM2837SDHCSlot* slot = new BCM2837SDHCSlot();

    if (slot->init()) {
        if (slot->attach(this) && slot->start(this))
            return slot;

        slot->detach(this);
    }

    return nullptr;
}
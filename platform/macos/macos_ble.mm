// SPDX-License-Identifier: GPL-3.0-or-later
// ZMK Studio over Bluetooth LE with CoreBluetooth. UUIDs and characteristic properties come from
// ZMK app/src/studio/uuid.h and gatt_rpc_transport.c: one characteristic, write + indicate, both
// only on an encrypted link.
#include "../ble.h"

#import <CoreBluetooth/CoreBluetooth.h>
#import <Foundation/Foundation.h>

static NSString *const kService = @"00000000-0196-6107-C967-C5CFB1C2482A";
static NSString *const kRpc = @"00000001-0196-6107-C967-C5CFB1C2482A";

// CoreBluetooth answers on its own queue; the callers here are synchronous and wait on `cond_`.
@interface KscfgBleLink : NSObject <CBCentralManagerDelegate, CBPeripheralDelegate>
@end

@implementation KscfgBleLink {
    NSCondition *cond_;
    CBCentralManager *central_;
    CBPeripheral *peripheral_;
    CBCharacteristic *rpc_;
    NSMutableData *received_;
    NSString *failure_;
    CBManagerState state_;
    BOOL ready_;
    NSUInteger acked_;
}

- (instancetype)init {
    if ((self = [super init])) {
        cond_ = [[NSCondition alloc] init];
        received_ = [NSMutableData data];
        central_ = [[CBCentralManager alloc]
            initWithDelegate:self
                       queue:dispatch_queue_create("community.kscfg.ble", DISPATCH_QUEUE_SERIAL)
                     options:@{CBCentralManagerOptionShowPowerAlertKey : @NO}];
    }
    return self;
}

- (void)update:(void (^)(void))change {
    [cond_ lock];
    change();
    [cond_ broadcast];
    [cond_ unlock];
}

- (void)fail:(NSString *)what error:(NSError *)error {
    [self update:^{
        if (!self->failure_) {
            self->failure_ = error ? [NSString stringWithFormat:@"%@: %@", what, error.localizedDescription]
                                   : what;
        }
    }];
}

// Waits until done() holds. A lost link or a timeout is an error.
- (kinesis::Error)waitFor:(BOOL (^)(void))done seconds:(NSTimeInterval)seconds what:(const char *)what {
    NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:seconds];
    kinesis::Error e;
    [cond_ lock];
    while (!failure_ && !done()) {
        if (![cond_ waitUntilDate:deadline]) break;
    }
    if (failure_) e = kinesis::make_error(kinesis::ERR_IO, "Bluetooth link failed", 0, failure_.UTF8String);
    else if (!done()) e = kinesis::make_error(kinesis::ERR_IO, "Bluetooth timeout", 0, what);
    [cond_ unlock];
    return e;
}

- (kinesis::Error)powerOn {
    // The first use shows the system's permission question, which needs time to be answered.
    const kinesis::Error e = [self waitFor:^BOOL {
        return self->state_ != CBManagerStateUnknown && self->state_ != CBManagerStateResetting;
    } seconds:60 what:"waiting for the Bluetooth permission or adapter"];
    if (!e.ok()) return e;
    [cond_ lock];
    const CBManagerState state = state_;
    [cond_ unlock];
    if (state == CBManagerStatePoweredOn) return kinesis::Error();
    if (state == CBManagerStateUnauthorized) {
        return kinesis::make_error(kinesis::ERR_PERMISSION,
                                   "Bluetooth is not allowed for this program; allow it in System Settings > "
                                   "Privacy & Security > Bluetooth");
    }
    if (state == CBManagerStatePoweredOff) return kinesis::make_error(kinesis::ERR_IO, "Bluetooth is off");
    return kinesis::make_error(kinesis::ERR_UNSUPPORTED, "this computer has no Bluetooth LE");
}

- (NSArray<CBPeripheral *> *)connectedKeyboards {
    return [central_ retrieveConnectedPeripheralsWithServices:@[ [CBUUID UUIDWithString:kService] ]];
}

- (kinesis::Error)connect:(NSString *)identifier {
    kinesis::Error e = [self powerOn];
    if (!e.ok()) return e;
    for (CBPeripheral *p in [self connectedKeyboards]) {
        if ([p.identifier.UUIDString caseInsensitiveCompare:identifier] == NSOrderedSame) peripheral_ = p;
    }
    if (!peripheral_) {
        return kinesis::make_error(kinesis::ERR_NOT_FOUND,
                                   "keyboard is not connected over Bluetooth, or its firmware has no ZMK Studio; "
                                   "pair it in System Settings > Bluetooth first",
                                   0, identifier.UTF8String);
    }
    peripheral_.delegate = self;
    [central_ connectPeripheral:peripheral_ options:nil];
    return [self waitFor:^BOOL { return self->ready_; } seconds:30 what:"opening the ZMK Studio service"];
}

- (kinesis::Error)send:(NSData *)data {
    // The without-response limit is one packet (MTU - 3). The firmware ignores write offsets, so a
    // longer write must never be split by the system.
    const NSUInteger limit =
        [peripheral_ maximumWriteValueLengthForType:CBCharacteristicWriteWithoutResponse];
    const NSUInteger step = limit > 0 ? limit : 20;
    for (NSUInteger at = 0; at < data.length; at += step) {
        [cond_ lock];
        const NSUInteger want = acked_ + 1;
        [cond_ unlock];
        [peripheral_ writeValue:[data subdataWithRange:NSMakeRange(at, MIN(step, data.length - at))]
              forCharacteristic:rpc_
                           type:CBCharacteristicWriteWithResponse];
        const kinesis::Error e =
            [self waitFor:^BOOL { return self->acked_ >= want; } seconds:10 what:"sending a request"];
        if (!e.ok()) return e;
    }
    return kinesis::Error();
}

- (kinesis::Error)receive:(std::string *)bytes {
    const kinesis::Error e =
        [self waitFor:^BOOL { return self->received_.length > 0; } seconds:5 what:"waiting for an answer"];
    if (!e.ok()) return e;
    [cond_ lock];
    if (bytes) bytes->assign(static_cast<const char *>(received_.bytes), received_.length);
    received_.length = 0;
    [cond_ unlock];
    return e;
}

- (void)disconnect {
    // Drops only this program's use of the link; the keyboard stays connected to the system.
    if (peripheral_) [central_ cancelPeripheralConnection:peripheral_];
    central_.delegate = nil;
}

- (void)centralManagerDidUpdateState:(CBCentralManager *)central {
    const CBManagerState state = central.state;
    [self update:^{ self->state_ = state; }];
}

- (void)centralManager:(CBCentralManager *)central didConnectPeripheral:(CBPeripheral *)peripheral {
    (void)central;
    [peripheral discoverServices:@[ [CBUUID UUIDWithString:kService] ]];
}

- (void)centralManager:(CBCentralManager *)central
    didFailToConnectPeripheral:(CBPeripheral *)peripheral
                         error:(NSError *)error {
    (void)central;
    (void)peripheral;
    [self fail:@"cannot connect" error:error];
}

- (void)centralManager:(CBCentralManager *)central
    didDisconnectPeripheral:(CBPeripheral *)peripheral
                      error:(NSError *)error {
    (void)central;
    (void)peripheral;
    [self fail:@"keyboard disconnected" error:error];
}

- (void)peripheral:(CBPeripheral *)peripheral didDiscoverServices:(NSError *)error {
    CBService *service = peripheral.services.firstObject;
    if (error || !service) return [self fail:@"ZMK Studio service not found" error:error];
    [peripheral discoverCharacteristics:@[ [CBUUID UUIDWithString:kRpc] ] forService:service];
}

- (void)peripheral:(CBPeripheral *)peripheral
    didDiscoverCharacteristicsForService:(CBService *)service
                                   error:(NSError *)error {
    CBCharacteristic *c = service.characteristics.firstObject;
    if (error || !c) return [self fail:@"ZMK Studio characteristic not found" error:error];
    [self update:^{ self->rpc_ = c; }];
    [peripheral setNotifyValue:YES forCharacteristic:c];
}

- (void)peripheral:(CBPeripheral *)peripheral
    didUpdateNotificationStateForCharacteristic:(CBCharacteristic *)characteristic
                                          error:(NSError *)error {
    (void)peripheral;
    if (error || !characteristic.isNotifying) return [self fail:@"keyboard refused the ZMK Studio link" error:error];
    [self update:^{ self->ready_ = YES; }];
}

- (void)peripheral:(CBPeripheral *)peripheral
    didWriteValueForCharacteristic:(CBCharacteristic *)characteristic
                             error:(NSError *)error {
    (void)peripheral;
    (void)characteristic;
    if (error) return [self fail:@"write refused" error:error];
    [self update:^{ ++self->acked_; }];
}

- (void)peripheral:(CBPeripheral *)peripheral
    didUpdateValueForCharacteristic:(CBCharacteristic *)characteristic
                              error:(NSError *)error {
    (void)peripheral;
    if (error) return [self fail:@"read failed" error:error];
    NSData *value = characteristic.value;
    [self update:^{ if (value) [self->received_ appendData:value]; }];
}

@end

namespace kinesis {

Error platform_list_ble_devices(std::vector<BleDevice> *out) {
    out->clear();
    @autoreleasepool {
        KscfgBleLink *link = [[KscfgBleLink alloc] init];
        const Error e = [link powerOn];
        if (e.ok()) {
            for (CBPeripheral *p in [link connectedKeyboards]) {
                BleDevice d;
                d.id = p.identifier.UUIDString.UTF8String;
                d.name = p.name ? p.name.UTF8String : "";
                out->push_back(d);
            }
        }
        [link disconnect];
        return e;
    }
}

BleTransport::BleTransport() : link_(0) {}
BleTransport::~BleTransport() { close(); }

void BleTransport::close() {
    if (!link_) return;
    @autoreleasepool {
        KscfgBleLink *link = CFBridgingRelease(link_);
        [link disconnect];
    }
    link_ = 0;
}

Error BleTransport::open(const std::string &id) {
    close();
    id_ = id;
    @autoreleasepool {
        KscfgBleLink *link = [[KscfgBleLink alloc] init];
        const Error e = [link connect:@(id.c_str())];
        if (e.ok()) link_ = const_cast<void *>(CFBridgingRetain(link));
        else [link disconnect];
        return e;
    }
}

Error BleTransport::write(const std::string &bytes) {
    if (!link_) return make_error(ERR_IO, "Bluetooth link is not open");
    @autoreleasepool {
        return [(__bridge KscfgBleLink *)link_ send:[NSData dataWithBytes:bytes.data() length:bytes.size()]];
    }
}

Error BleTransport::read(std::string *bytes) {
    if (!link_) return make_error(ERR_IO, "Bluetooth link is not open");
    @autoreleasepool {
        return [(__bridge KscfgBleLink *)link_ receive:bytes];
    }
}

} // namespace kinesis

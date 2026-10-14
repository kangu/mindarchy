#pragma once
#import <Foundation/Foundation.h>

struct OMMSpotlightText {
    bool ok = false;
    NSString *title = nil;
    NSString *text = nil;
};

// Plain text Spotlight can index from a mindarchy v1 document. Image payloads,
// styles, and file paths are left out.
OMMSpotlightText ommSpotlightText(NSData *data);

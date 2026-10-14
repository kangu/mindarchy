#import <CoreSpotlight/CoreSpotlight.h>
#import "spotlighttext.h"

@interface OMMSpotlightImporter : CSImportExtension
@end

@implementation OMMSpotlightImporter
- (BOOL)updateAttributes:(CSSearchableItemAttributeSet *)attributes
            forFileAtURL:(NSURL *)contentURL
                   error:(NSError **)error {
    BOOL scoped = [contentURL startAccessingSecurityScopedResource];
    NSError *readError = nil;
    NSData *data = [NSData dataWithContentsOfURL:contentURL options:NSDataReadingMappedIfSafe error:&readError];
    if (scoped) [contentURL stopAccessingSecurityScopedResource];
    if (!data) {
        if (error) *error = readError;
        return NO;
    }
    OMMSpotlightText extracted = ommSpotlightText(data);
    if (!extracted.ok) {
        if (error) *error = [NSError errorWithDomain:@"org.mindarchy.omm" code:1 userInfo:@{
            NSLocalizedDescriptionKey: @"The file is not a Mindarchy document."
        }];
        return NO;
    }
    if (extracted.title.length) attributes.title = extracted.title;
    attributes.textContent = extracted.text ?: @"";
    attributes.kind = @"Mindarchy map";
    NSString *summary = extracted.text ?: @"";
    if (summary.length > 240) summary = [[summary substringToIndex:240] stringByAppendingString:@"…"];
    attributes.contentDescription = summary;
    return YES;
}
@end

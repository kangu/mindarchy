#import "spotlighttext.h"

static NSString *plainFragment(NSString *value) {
    if (value.length == 0) return @"";
    NSError *error = nil;
    NSRegularExpression *markup = [NSRegularExpression regularExpressionWithPattern:@"<[A-Za-z/!][^>]*>"
        options:0 error:&error];
    if (!markup || [markup numberOfMatchesInString:value options:0 range:NSMakeRange(0, value.length)] == 0)
        return [value stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    NSMutableString *text = [value mutableCopy];
    NSRegularExpression *blocks = [NSRegularExpression regularExpressionWithPattern:@"<(style|script)\\b[^>]*>.*?</\\1>"
        options:NSRegularExpressionCaseInsensitive | NSRegularExpressionDotMatchesLineSeparators error:nil];
    [blocks replaceMatchesInString:text options:0 range:NSMakeRange(0, text.length) withTemplate:@" "];
    NSRegularExpression *breaks = [NSRegularExpression regularExpressionWithPattern:@"<br\\s*/?>|</p>|</div>"
        options:NSRegularExpressionCaseInsensitive error:nil];
    [breaks replaceMatchesInString:text options:0 range:NSMakeRange(0, text.length) withTemplate:@"\n"];
    [markup replaceMatchesInString:text options:0 range:NSMakeRange(0, text.length) withTemplate:@""];
    NSArray *entities = @[@"&lt;", @"<", @"&gt;", @">", @"&quot;", @"\"", @"&apos;", @"'", @"&nbsp;", @" "];
    for (NSUInteger i = 0; i < entities.count; i += 2)
        [text replaceOccurrencesOfString:entities[i] withString:entities[i + 1]
            options:NSCaseInsensitiveSearch range:NSMakeRange(0, text.length)];
    [text replaceOccurrencesOfString:@"&amp;" withString:@"&" options:NSCaseInsensitiveSearch range:NSMakeRange(0, text.length)];
    NSRegularExpression *numeric = [NSRegularExpression regularExpressionWithPattern:@"&#(x[0-9A-Fa-f]+|[0-9]+);"
        options:0 error:nil];
    NSArray *matches = [numeric matchesInString:text options:0 range:NSMakeRange(0, text.length)];
    for (NSTextCheckingResult *match in matches.reverseObjectEnumerator) {
        NSString *token = [text substringWithRange:[match rangeAtIndex:1]];
        unsigned int value = 0;
        NSScanner *scanner = [NSScanner scannerWithString:token];
        BOOL parsed = NO;
        if ([token hasPrefix:@"x"] || [token hasPrefix:@"X"]) {
            scanner.scanLocation = 1;
            parsed = [scanner scanHexInt:&value] && scanner.scanLocation == token.length;
        } else {
            int number = 0;
            parsed = [scanner scanInt:&number] && number > 0 && scanner.scanLocation == token.length;
            value = (unsigned int)number;
        }
        if (!parsed || value == 0 || value > 0x10FFFF) continue;
        unichar chars[2] = {0, 0};
        NSUInteger count = 0;
        if (value <= 0xFFFF) chars[count++] = (unichar)value;
        else {
            value -= 0x10000;
            chars[count++] = (unichar)(0xD800 + (value >> 10));
            chars[count++] = (unichar)(0xDC00 + (value & 0x3FF));
        }
        [text replaceCharactersInRange:match.range withString:[NSString stringWithCharacters:chars length:count]];
    }
    return [text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
}

static void appendPiece(NSMutableString *text, NSString *piece, NSUInteger limit) {
    piece = plainFragment(piece);
    if (piece.length == 0 || text.length >= limit) return;
    if (text.length) [text appendString:@"\n"];
    NSUInteger room = limit - text.length;
    [text appendString:piece.length > room ? [piece substringToIndex:room] : piece];
}

static void appendNode(NSMutableString *text, NSString **title, NSDictionary *node, NSUInteger limit) {
    NSString *nodeText = [node[@"text"] isKindOfClass:NSString.class] ? node[@"text"] : @"";
    NSNumber *parent = [node[@"parent"] isKindOfClass:NSNumber.class] ? node[@"parent"] : nil;
    if (parent && parent.integerValue < 0 && title && *title == nil) {
        NSString *candidate = plainFragment(nodeText);
        if (candidate.length) *title = candidate.length > 200 ? [candidate substringToIndex:200] : candidate;
    }
    appendPiece(text, nodeText, limit);
    if ([node[@"notes"] isKindOfClass:NSString.class]) appendPiece(text, node[@"notes"], limit);
    NSDictionary *calendar = [node[@"calendar"] isKindOfClass:NSDictionary.class] ? node[@"calendar"] : nil;
    NSDictionary *entries = [calendar[@"entries"] isKindOfClass:NSDictionary.class] ? calendar[@"entries"] : nil;
    for (id value in entries.allValues)
        if ([value isKindOfClass:NSString.class]) appendPiece(text, value, limit);
    NSArray *resources = [node[@"resources"] isKindOfClass:NSArray.class] ? node[@"resources"] : nil;
    for (id item in resources) {
        if (![item isKindOfClass:NSDictionary.class]) continue;
        if ([item[@"name"] isKindOfClass:NSString.class]) appendPiece(text, item[@"name"], limit);
    }
}

OMMSpotlightText ommSpotlightText(NSData *data) {
    OMMSpotlightText result;
    if (data.length == 0 || data.length > 64 * 1024 * 1024) return result;
    id json = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
    if (![json isKindOfClass:NSDictionary.class]) return result;
    NSDictionary *document = json;
    if (![document[@"format"] isEqual:@"mindarchy"] || ![document[@"version"] isEqual:@1]) return result;
    if (![document[@"nodes"] isKindOfClass:NSArray.class]) return result;
    NSMutableString *text = [NSMutableString string];
    NSString *title = nil;
    for (id node in document[@"nodes"]) {
        if (![node isKindOfClass:NSDictionary.class]) continue;
        appendNode(text, &title, node, 256 * 1024);
    }
    result.ok = true;
    result.title = title;
    result.text = text;
    return result;
}

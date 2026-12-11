// CircleScope Viewer's Quick Look extension: the Finder's icons and Quick
// Look's previews of a recipe (.circlescope, Recipe.h) show its drawing.
//
// A recipe is a zip, and the drawing is in it as thumbnail.png, put there
// when it was saved. This reads that one entry out of the zip and draws it
// at the size asked for. A recipe without one (saved before thumbnails, or
// while its scope drew nothing) gets the Finder's plain icon.
//
// No JUCE here: an extension should be small and start fast, and a zip's
// directory is simple enough to walk by hand.

#import <AppKit/AppKit.h>
#import <QuickLookThumbnailing/QuickLookThumbnailing.h>
#include <zlib.h>

@interface CircleScopeThumbnailProvider : QLThumbnailProvider
@end

static uint16_t u16 (const uint8_t* p) { return (uint16_t) (p[0] | p[1] << 8); }
static uint32_t u32 (const uint8_t* p) { return (uint32_t) p[0] | (uint32_t) p[1] << 8 | (uint32_t) p[2] << 16 | (uint32_t) p[3] << 24; }

// The bytes of the entry with that name, or nil. Stored and deflated
// entries both; no zip64, which a recipe never needs.
static NSData* zipEntry (NSData* zip, const char* wanted)
{
    const uint8_t* bytes = zip.bytes;
    const size_t length = zip.length, wantedLength = strlen (wanted);
    if (length < 22)
        return nil;

    // The end of central directory record, found from the back (past a comment, if any).
    const uint8_t* end = NULL;
    for (size_t at = length - 22;; --at)
    {
        if (u32 (bytes + at) == 0x06054b50) { end = bytes + at; break; }
        if (at == 0 || length - 22 - at >= 0xffff) break;
    }
    if (end == NULL)
        return nil;

    size_t at = u32 (end + 16);
    for (unsigned entries = u16 (end + 10); entries > 0; --entries)
    {
        if (at + 46 > length || u32 (bytes + at) != 0x02014b50)
            return nil;
        const uint8_t* entry = bytes + at;
        const unsigned method = u16 (entry + 10), nameLength = u16 (entry + 28);
        const size_t packed = u32 (entry + 20), size = u32 (entry + 24), local = u32 (entry + 42);
        at += 46 + nameLength + u16 (entry + 30) + u16 (entry + 32);
        if (at > length)
            return nil;
        if (nameLength != wantedLength || memcmp (entry + 46, wanted, wantedLength) != 0)
            continue;

        if (local + 30 > length || u32 (bytes + local) != 0x04034b50)
            return nil;
        const size_t data = local + 30 + u16 (bytes + local + 26) + u16 (bytes + local + 28);
        if (data + packed > length || size > 64 * 1024 * 1024)
            return nil;

        if (method == 0)
            return [zip subdataWithRange:NSMakeRange (data, packed)];
        if (method != 8)
            return nil;

        NSMutableData* out = [NSMutableData dataWithLength:size];
        z_stream z = { 0 };
        if (inflateInit2 (&z, -MAX_WBITS) != Z_OK)
            return nil;
        z.next_in = (Bytef*) (bytes + data);
        z.avail_in = (uInt) packed;
        z.next_out = out.mutableBytes;
        z.avail_out = (uInt) size;
        const int result = inflate (&z, Z_FINISH);
        inflateEnd (&z);
        return result == Z_STREAM_END && z.total_out == size ? out : nil;
    }
    return nil;
}

@implementation CircleScopeThumbnailProvider

- (void) provideThumbnailForFileRequest:(QLFileThumbnailRequest*) request
                      completionHandler:(void (^) (QLThumbnailReply* _Nullable, NSError* _Nullable)) handler
{
    NSError* error = nil;
    NSData* zip = [NSData dataWithContentsOfURL:request.fileURL options:NSDataReadingMappedIfSafe error:&error];
    NSData* png = zip != nil ? zipEntry (zip, "thumbnail.png") : nil;
    NSBitmapImageRep* picture = png != nil ? [NSBitmapImageRep imageRepWithData:png] : nil;
    if (picture == nil || picture.pixelsWide <= 0 || picture.pixelsHigh <= 0)
    {
        handler (nil, error ?: [NSError errorWithDomain:NSCocoaErrorDomain code:NSFileReadCorruptFileError userInfo:nil]);
        return;
    }

    // As large as fits the size asked for, keeping its shape.
    const CGSize most = request.maximumSize;
    const CGFloat w = picture.pixelsWide, h = picture.pixelsHigh;
    const CGFloat fit = MIN (most.width / w, most.height / h);
    const CGSize size = CGSizeMake (MAX (1.0, round (w * fit)), MAX (1.0, round (h * fit)));

    handler ([QLThumbnailReply replyWithContextSize:size currentContextDrawingBlock:^BOOL
    {
        [NSGraphicsContext currentContext].imageInterpolation = NSImageInterpolationHigh;
        return [picture drawInRect:NSMakeRect (0, 0, size.width, size.height)
                          fromRect:NSZeroRect
                         operation:NSCompositingOperationCopy
                          fraction:1.0
                    respectFlipped:YES
                             hints:nil];
    }], nil);
}

@end

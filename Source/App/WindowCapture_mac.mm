// A picture of one of the app's own windows on macOS, through ScreenCaptureKit (macOS 14 and
// newer). macOS asks once for Screen Recording permission; until it's given this returns nothing
// and the app falls back to a screenshot of the screen.
#include "ScreenTools.h"
#import <AppKit/AppKit.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>

namespace ScreenTools
{
namespace
{
juce::Image toImage (CGImageRef cg)
{
    const auto w = (int) CGImageGetWidth (cg), h = (int) CGImageGetHeight (cg);
    if (w <= 0 || h <= 0)
        return {};
    juce::Image image (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
    juce::Image::BitmapData data (image, juce::Image::BitmapData::readWrite);
    auto space = CGColorSpaceCreateDeviceRGB();
    auto context = CGBitmapContextCreate (data.data, (size_t) w, (size_t) h, 8, (size_t) data.lineStride, space,
                                          (uint32_t) kCGImageAlphaPremultipliedFirst | (uint32_t) kCGBitmapByteOrder32Little);
    CGColorSpaceRelease (space);
    if (context == nullptr)
        return {};
    CGContextDrawImage (context, CGRectMake (0, 0, w, h), cg);
    CGContextRelease (context);
    return image.convertedToFormat (juce::Image::RGB);
}
} // namespace

juce::Image grabWindow (juce::Component& window, juce::String& error)
{
    error = "Couldn't take a picture of the plugin's window (check Screen Recording for eMIMICmkr in "
            "System Settings > Privacy & Security).";
    auto* peer = window.getPeer();
    auto* view = peer != nullptr ? (NSView*) peer->getNativeHandle() : nil;
    if (view == nil || view.window == nil)
        return {};

    if (@available (macOS 14.0, *))
    {
        const auto windowId = (CGWindowID) view.window.windowNumber;
        const auto scale = view.window.backingScaleFactor;
        __block CGImageRef result = nullptr;
        dispatch_semaphore_t done = dispatch_semaphore_create (0);
        // ScreenCaptureKit answers on its own queue, so waiting here doesn't block it.
        [SCShareableContent getShareableContentExcludingDesktopWindows: NO
                                                   onScreenWindowsOnly: NO
                                                     completionHandler: ^(SCShareableContent* content, NSError*)
        {
            SCWindow* found = nil;
            for (SCWindow* w in content.windows)
                if (w.windowID == windowId)
                    found = w;
            if (found == nil)
            {
                dispatch_semaphore_signal (done);
                return;
            }
            SCContentFilter* filter = [[SCContentFilter alloc] initWithDesktopIndependentWindow: found];
            SCStreamConfiguration* config = [[SCStreamConfiguration alloc] init];
            config.width = (size_t) (found.frame.size.width * scale);
            config.height = (size_t) (found.frame.size.height * scale);
            config.showsCursor = NO;
            [SCScreenshotManager captureImageWithFilter: filter
                                          configuration: config
                                      completionHandler: ^(CGImageRef image, NSError*)
            {
                if (image != nullptr)
                    result = CGImageRetain (image);
                dispatch_semaphore_signal (done);
            }];
           #if ! __has_feature(objc_arc)
            [filter release];
            [config release];
           #endif
        }];
        dispatch_semaphore_wait (done, dispatch_time (DISPATCH_TIME_NOW, 5 * (int64_t) NSEC_PER_SEC));
       #if ! __has_feature(objc_arc)
        dispatch_release (done);
       #endif
        if (result == nullptr)
            return {};
        auto image = toImage (result);
        CGImageRelease (result);
        if (image.isValid())
            error = {};
        return image;
    }
    return {};
}
} // namespace ScreenTools

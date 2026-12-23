/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "mozilla/layers/NativeLayerWaylandSurfaceHandler.h"

#include <libdrm/drm_fourcc.h>

#include <algorithm>
#include <cmath>

#include "GLBlitHelper.h"
#include "GLContext.h"
#include "mozilla/gfx/2D.h"
#include "mozilla/gfx/DataSurfaceHelpers.h"
#include "mozilla/gfx/Logging.h"
#include "mozilla/gfx/Swizzle.h"
#include "mozilla/webrender/RenderThread.h"
#include "mozilla/widget/nsWaylandDisplay.h"
#include "nsRegion.h"

namespace mozilla {
namespace layers {

using gfx::BackendType;
using gfx::DataSourceSurface;
using gfx::DrawTarget;
using gfx::IntPoint;
using gfx::IntRect;
using gfx::IntRegion;
using gfx::IntSize;
using gfx::Matrix4x4;
using gfx::SurfaceFormat;
using gl::GLContext;

NativeLayerWaylandSurfaceHandler::NativeLayerWaylandSurfaceHandler(
    const gfx::IntSize& aSize, SurfacePoolHandleWayland* aSurfacePoolHandle)
    : mSize(aSize), mSurfacePoolHandle(aSurfacePoolHandle) {
  MOZ_RELEASE_ASSERT(mSurfacePoolHandle,
                     "Need a non-null surface pool handle.");
}

NativeLayerWaylandSurfaceHandler::~NativeLayerWaylandSurfaceHandler() {
  if (mDrawBuffer) {
    mSurfacePoolHandle->ReturnDrawTarget(std::move(mDrawBuffer));
  }
}

RefPtr<DrawTarget> NativeLayerWaylandSurfaceHandler::NextSurfaceAsDrawTarget(
    const widget::WaylandSurfaceLock* aProofOfLock, const IntRect& aDisplayRect,
    const IntRegion& aUpdateRegion, BackendType aBackendType,
    RefPtr<widget::DRMFormat> aDRMFormat) {
  mDisplayRect = aDisplayRect;

  if (aProofOfLock && !mSurfacePoolHandle->gl()) {
    if (!mDrawBuffer) {
      mDrawBuffer = mSurfacePoolHandle->ObtainDrawTarget(mSize);
    }
    // The layer may be painted several times before it's committed.
    AddDirtyRegion(aUpdateRegion);
    return mDrawBuffer;
  }
  mDirtyRegion = aUpdateRegion;

  MOZ_DIAGNOSTIC_ASSERT(!mInProgressBuffer);
  if (mFrontBuffer &&
      !SurfacePoolHandleWayland::IsBufferInUse(mFrontBuffer, aProofOfLock)) {
    // the Wayland compositor released the buffer early, we can reuse it
    mInProgressBuffer = std::move(mFrontBuffer);
  } else {
    mInProgressBuffer = mSurfacePoolHandle->ObtainBufferFromPool(
        aProofOfLock, mSize, aDRMFormat);
    if (mFrontBuffer) {
      ReadBackFrontBuffer(aProofOfLock);
      mSurfacePoolHandle->ReturnBufferToPool(aProofOfLock, mFrontBuffer);
      mFrontBuffer = nullptr;
    }
  }
  MOZ_DIAGNOSTIC_ASSERT(!mFrontBuffer);

  if (!mInProgressBuffer) {
    gfxCriticalError() << "Failed to obtain buffer";
    wr::RenderThread::Get()->HandleWebRenderError(
        wr::WebRenderError::NEW_SURFACE);
    return nullptr;
  }

  MOZ_DIAGNOSTIC_ASSERT(
      !SurfacePoolHandleWayland::IsBufferInUse(mInProgressBuffer, aProofOfLock),
      "Reusing attached buffer!");

  return mInProgressBuffer->Lock();
}

Maybe<GLuint> NativeLayerWaylandSurfaceHandler::NextSurfaceAsFramebuffer(
    const widget::WaylandSurfaceLock* aProofOfLock, const IntRect& aDisplayRect,
    const IntRegion& aUpdateRegion, bool aNeedsDepth,
    RefPtr<widget::DRMFormat> aDRMFormat) {
  mDisplayRect = aDisplayRect;
  mDirtyRegion = IntRegion(aUpdateRegion);

  MOZ_DIAGNOSTIC_ASSERT(!mInProgressBuffer);
  if (mFrontBuffer &&
      !SurfacePoolHandleWayland::IsBufferInUse(mFrontBuffer, aProofOfLock)) {
    // the Wayland compositor released the buffer early, we can reuse it
    mInProgressBuffer = std::move(mFrontBuffer);
  } else {
    mInProgressBuffer = mSurfacePoolHandle->ObtainBufferFromPool(
        aProofOfLock, mSize, aDRMFormat);
  }

  MOZ_DIAGNOSTIC_ASSERT(mInProgressBuffer,
                        "NativeLayerWaylandRender: Failed to obtain buffer");
  if (!mInProgressBuffer) {
    return Nothing();
  }

  MOZ_DIAGNOSTIC_ASSERT(
      !SurfacePoolHandleWayland::IsBufferInUse(mInProgressBuffer, aProofOfLock),
      "Reusing attached buffer!");

  // get the framebuffer before handling partial damage so we don't accidently
  // create one without depth buffer
  Maybe<GLuint> fbo = mSurfacePoolHandle->GetFramebufferForBuffer(
      mInProgressBuffer, aNeedsDepth);
  MOZ_DIAGNOSTIC_ASSERT(
      fbo, "NativeLayerWaylandRender: Failed to create framebuffer!");
  if (!fbo) {
    return Nothing();
  }

  if (mFrontBuffer) {
    ReadBackFrontBuffer(aProofOfLock);
    mSurfacePoolHandle->ReturnBufferToPool(aProofOfLock, mFrontBuffer);
    mFrontBuffer = nullptr;
  }

  return fbo;
}

void NativeLayerWaylandSurfaceHandler::ReadBackFrontBuffer(
    const widget::WaylandSurfaceLock* aProofOfLock) {
  IntRegion copyRegion = IntRegion(mDisplayRect);
  copyRegion.SubOut(mDirtyRegion);

  if (!copyRegion.IsEmpty()) {
    if (mSurfacePoolHandle->gl()) {
      mSurfacePoolHandle->gl()->MakeCurrent();
      Maybe<GLuint> sourceFB =
          mSurfacePoolHandle->GetFramebufferForBuffer(mFrontBuffer, false);
      MOZ_DIAGNOSTIC_ASSERT(sourceFB,
                            "NativeLayerWaylandRender: Failed to get "
                            "mFrontBuffer framebuffer!");
      if (!sourceFB) {
        return;
      }
      Maybe<GLuint> destFB =
          mSurfacePoolHandle->GetFramebufferForBuffer(mInProgressBuffer, false);
      MOZ_DIAGNOSTIC_ASSERT(destFB,
                            "NativeLayerWaylandRender: Failed to get "
                            "mInProgressBuffer framebuffer!");
      if (!destFB) {
        return;
      }

      mSurfacePoolHandle->gl()->fBindFramebuffer(LOCAL_GL_READ_FRAMEBUFFER,
                                                 sourceFB.value());
      mSurfacePoolHandle->gl()->fBindFramebuffer(LOCAL_GL_DRAW_FRAMEBUFFER,
                                                 destFB.value());

      for (auto iter = copyRegion.RectIter(); !iter.Done(); iter.Next()) {
        gfx::IntRect r = iter.Get();
        mSurfacePoolHandle->gl()->BlitHelper()->BlitFramebuffer(
            r, r, LOCAL_GL_NEAREST);
      }
    } else {
      RefPtr<DrawTarget> frontDT = mFrontBuffer->Lock();
      RefPtr<DrawTarget> dt = mInProgressBuffer->Lock();
      if (!frontDT || !dt) {
        return;
      }
      RefPtr<gfx::SourceSurface> dataSourceSurface = frontDT->Snapshot();

      for (auto iter = copyRegion.RectIter(); !iter.Done(); iter.Next()) {
        IntRect r = iter.Get();
        dt->CopySurface(dataSourceSurface, r, IntPoint(r.x, r.y));
      }
    }
  }
}

bool NativeLayerWaylandSurfaceHandler::CommitFrontBufferToScreenLocked(
    const widget::WaylandSurfaceLock* aProofOfLock) {
  if (mDrawBuffer) {
    return CommitDrawBuffer(aProofOfLock);
  }

  // Don't operate over hidden layers
  mDirtyRegion.SetEmpty();

  if (auto* surface = mFrontBuffer->GetDMABufSurface()) {
    surface->FenceWait();
  }

  return true;
}

static constexpr Corner kCorners[] = {eCornerTopLeft, eCornerTopRight,
                                      eCornerBottomRight, eCornerBottomLeft};

static gfx::Rect CornerRect(const gfx::RoundedRect& aClip, Corner aCorner) {
  const gfx::Size radius = aClip.corners.radii[aCorner];
  const bool right =
      aCorner == eCornerTopRight || aCorner == eCornerBottomRight;
  const bool bottom =
      aCorner == eCornerBottomLeft || aCorner == eCornerBottomRight;
  return gfx::Rect(right ? aClip.rect.XMost() - radius.width : aClip.rect.x,
                   bottom ? aClip.rect.YMost() - radius.height : aClip.rect.y,
                   radius.width, radius.height);
}

/* static */
IntRegion NativeLayerWaylandSurfaceHandler::CornerRegion(
    const Maybe<gfx::RoundedRect>& aClip) {
  IntRegion region;
  if (aClip) {
    for (Corner corner : kCorners) {
      region.OrWith(gfx::RoundedOut(CornerRect(*aClip, corner)));
    }
  }
  return region;
}

// Multiplies the premultiplied 32bit pixels of aRegion with the coverage of the
// rounded corners.
static void ApplyRoundedClip(uint8_t* aData, int32_t aStride,
                             const IntRegion& aRegion,
                             const gfx::RoundedRect& aClip) {
  for (Corner corner : kCorners) {
    const gfx::Size radius = aClip.corners.radii[corner];
    if (radius.IsEmpty()) {
      continue;
    }
    const gfx::Rect cornerRect = CornerRect(aClip, corner);
    const bool right =
        corner == eCornerTopRight || corner == eCornerBottomRight;
    const bool bottom =
        corner == eCornerBottomLeft || corner == eCornerBottomRight;
    const gfx::Point center(right ? cornerRect.x : cornerRect.XMost(),
                            bottom ? cornerRect.y : cornerRect.YMost());
    IntRegion region;
    region.And(aRegion, gfx::RoundedOut(cornerRect));
    for (auto iter = region.RectIter(); !iter.Done(); iter.Next()) {
      const IntRect r = iter.Get();
      for (int32_t y = r.y; y < r.YMost(); y++) {
        uint8_t* pixel = aData + y * aStride + r.x * 4;
        for (int32_t x = r.x; x < r.XMost(); x++, pixel += 4) {
          // Approximated distance to the ellipse, exact for circles.
          const float dx = (x + 0.5f - center.x) / radius.width;
          const float dy = (y + 0.5f - center.y) / radius.height;
          const float length = std::hypot(dx, dy);
          const float gradient =
              std::hypot(dx / radius.width, dy / radius.height);
          if (gradient == 0.0f) {
            continue;
          }
          const float coverage = 0.5f - length * (length - 1.0f) / gradient;
          if (coverage >= 1.0f) {
            continue;
          }
          const uint32_t alpha =
              static_cast<uint32_t>(std::max(coverage, 0.0f) * 255.0f + 0.5f);
          for (int i = 0; i < 4; i++) {
            pixel[i] = (pixel[i] * alpha + 127) / 255;
          }
        }
      }
    }
  }
}

bool NativeLayerWaylandSurfaceHandler::SetRoundedClip(
    const Maybe<gfx::RoundedRect>& aClip) {
  if (aClip == mRoundedClip) {
    return false;
  }
  IntRegion changed;
  changed.Or(CornerRegion(mRoundedClip), CornerRegion(aClip));
  changed.AndWith(IntRect({}, mSize));
  mRoundedClip = aClip;
  if (changed.IsEmpty()) {
    return false;
  }
  AddDirtyRegion(changed);
  return true;
}

void NativeLayerWaylandSurfaceHandler::AddDirtyRegion(
    const IntRegion& aRegion) {
  mDirtyRegion.OrWith(aRegion);
  for (auto& entry : mShmBuffers) {
    entry.mStaleRegion.OrWith(aRegion);
  }
}

NativeLayerWaylandSurfaceHandler::ShmBuffer*
NativeLayerWaylandSurfaceHandler::GetShmBuffer(
    const widget::WaylandSurfaceLock* aProofOfLock) {
  ShmBuffer* target = nullptr;
  uint64_t targetArea = 0;
  for (auto& entry : mShmBuffers) {
    IntRegion stale;
    stale.And(entry.mStaleRegion, mDisplayRect);
    const uint64_t area = stale.Area();
    const bool free =
        !SurfacePoolHandleWayland::IsBufferInUse(entry.mBuffer, aProofOfLock);
    // The front buffer can be attached again while the compositor reads it,
    // but it can't be written to.
    if ((free || (!area && entry.mBuffer == mFrontBuffer)) &&
        (!target || area < targetArea)) {
      target = &entry;
      targetArea = area;
    }
  }
  if (!target) {
    const bool swizzle = widget::WaylandDisplayGet()->UseShmABGR8888();
    RefPtr<widget::WaylandBuffer> buffer = mSurfacePoolHandle->ObtainShmBuffer(
        mSize, swizzle ? DRM_FORMAT_ABGR8888 : DRM_FORMAT_ARGB8888);
    if (!buffer || !buffer->GetImageData()) {
      gfxCriticalError() << "Failed to obtain buffer";
      return nullptr;
    }
    target = mShmBuffers.AppendElement(
        ShmBuffer{std::move(buffer), IntRegion(IntRect({}, mSize))});
  }
  return target;
}

bool NativeLayerWaylandSurfaceHandler::UpdateShmBuffer(ShmBuffer& aTarget) {
  IntRegion copyRegion;
  copyRegion.And(aTarget.mStaleRegion, mDisplayRect);
  if (copyRegion.IsEmpty()) {
    return true;
  }

  uint8_t* src = nullptr;
  IntSize size;
  int32_t srcStride = 0;
  SurfaceFormat format = SurfaceFormat::UNKNOWN;
  if (!mDrawBuffer->LockBits(&src, &size, &srcStride, &format)) {
    return false;
  }
  const bool swizzle = widget::WaylandDisplayGet()->UseShmABGR8888();
  auto* dst = static_cast<uint8_t*>(aTarget.mBuffer->GetImageData());
  const int32_t dstStride = mSize.width * 4;
  for (auto iter = copyRegion.RectIter(); !iter.Done(); iter.Next()) {
    const IntRect r = iter.Get();
    gfx::SwizzleData(src + r.y * srcStride + r.x * 4, srcStride, format,
                     dst + r.y * dstStride + r.x * 4, dstStride,
                     swizzle ? SurfaceFormat::R8G8B8A8 : format, r.Size());
  }
  if (mRoundedClip) {
    ApplyRoundedClip(dst, dstStride, copyRegion, *mRoundedClip);
  }
  mDrawBuffer->ReleaseBits(src);
  aTarget.mStaleRegion.SubOut(copyRegion);
  return true;
}

void NativeLayerWaylandSurfaceHandler::PrepareDrawBuffer(
    widget::WaylandSurface* aSurface) {
  if (!mDrawBufferReady || mDirtyRegion.IsEmpty()) {
    return;
  }
  ShmBuffer* target = nullptr;
  {
    widget::WaylandSurfaceLock lock(aSurface);
    target = GetShmBuffer(&lock);
  }
  // Only this thread attaches the buffer, so it stays free without the lock.
  if (target) {
    UpdateShmBuffer(*target);
  }
}

bool NativeLayerWaylandSurfaceHandler::CommitDrawBuffer(
    const widget::WaylandSurfaceLock* aProofOfLock) {
  ShmBuffer* target = GetShmBuffer(aProofOfLock);
  if (!target || !UpdateShmBuffer(*target)) {
    return false;
  }
  mDirtyRegion.SetEmpty();
  mFrontBuffer = target->mBuffer;
  return true;
}

void NativeLayerWaylandSurfaceHandler::NotifySurfaceReady(
    const widget::WaylandSurfaceLock* aProofOfLock) {
  if (mDrawBuffer) {
    mDrawBufferReady = true;
    return;
  }
  // NotifySurfaceReady() may be called even if NextSurfaceAsDrawTarget() fails.
  if (!mInProgressBuffer) {
    return;
  }

  MOZ_DIAGNOSTIC_ASSERT(!mFrontBuffer);
  mFrontBuffer = std::move(mInProgressBuffer);
  if (mSurfacePoolHandle->gl()) {
    if (auto* surface = mFrontBuffer->GetDMABufSurface()) {
      surface->FenceSet();
    }
    mSurfacePoolHandle->gl()->FlushIfHeavyGLCallsSinceLastFlush();
  }
}

bool NativeLayerWaylandSurfaceHandler::IsFrontBufferChanged() {
  return !mDirtyRegion.IsEmpty();
}

void NativeLayerWaylandSurfaceHandler::CopyFrontBufferToFrameBuffer(
    const widget::WaylandSurfaceLock* aProofOfLock, GLuint aFB) {
  if (!mFrontBuffer) {
    return;
  }

  mSurfacePoolHandle->gl()->MakeCurrent();

  Maybe<GLuint> sourceFB =
      mSurfacePoolHandle->GetFramebufferForBuffer(mFrontBuffer, true);
  MOZ_DIAGNOSTIC_ASSERT(
      sourceFB,
      "NativeLayerWaylandRender: Failed to get mFrontBuffer framebuffer!");
  if (!sourceFB) {
    return;
  }

  mSurfacePoolHandle->gl()->BlitHelper()->BlitFramebufferToFramebuffer(
      sourceFB.value(), aFB, IntRect(IntPoint(), mSize),
      IntRect(IntPoint(), mSize), LOCAL_GL_NEAREST);
}

gl::GLContext* NativeLayerWaylandSurfaceHandler::gl() {
  return mSurfacePoolHandle->gl();
}

void NativeLayerWaylandSurfaceHandler::DiscardBackbuffersLocked(
    const widget::WaylandSurfaceLock* aProofOfLock, bool aForce) {
  if (mDrawBuffer) {
    nsTArray<RefPtr<widget::WaylandBuffer>> unused;
    mShmBuffers.RemoveElementsBy([&](ShmBuffer& aEntry) {
      if (!aForce && (aEntry.mBuffer == mFrontBuffer ||
                      SurfacePoolHandleWayland::IsBufferInUse(aEntry.mBuffer,
                                                              aProofOfLock))) {
        return false;
      }
      unused.AppendElement(std::move(aEntry.mBuffer));
      return true;
    });
    mSurfacePoolHandle->ReturnShmBuffers(std::move(unused));
    if (aForce) {
      mFrontBuffer = nullptr;
    }
    return;
  }
  if (mInProgressBuffer && (!SurfacePoolHandleWayland::IsBufferInUse(
                                mInProgressBuffer, aProofOfLock) ||
                            aForce)) {
    mSurfacePoolHandle->ReturnBufferToPool(aProofOfLock, mInProgressBuffer);
    mInProgressBuffer = nullptr;
  }
  if (mFrontBuffer &&
      (!SurfacePoolHandleWayland::IsBufferInUse(mFrontBuffer, aProofOfLock) ||
       aForce)) {
    mSurfacePoolHandle->ReturnBufferToPool(aProofOfLock, mFrontBuffer);
    mFrontBuffer = nullptr;
  }
}

}  // namespace layers
}  // namespace mozilla

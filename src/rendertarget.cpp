#include "tre_rendertarget.h"

#include <atomic>

namespace tre {

// ============================================================================
// Helpers ...

static int kNativeDepthSize = 0;
static int kMaxMultiSampling = 0;

static GLuint           vaoEmpty = 0;
static std::atomic<int> vaoEmptyRefCount = 0;

static bool loadVaoEmpty()
{
  if (vaoEmptyRefCount.fetch_add(1, std::memory_order_relaxed) == 0)
  {
    glGenVertexArrays(1, &vaoEmpty);
    return (vaoEmpty != 0);
  }
  return true;
}

static void clearVaoEmpty()
{
  if (vaoEmptyRefCount.fetch_add(-1, std::memory_order_acquire) == 1)
  {
    glDeleteVertexArrays(1, &vaoEmpty);
  }
}

// ----------------------------------------------------------------------------

static void createColorAttachment(int w, int h, bool isHDR, bool isMultisampled, bool isSamplable,
                                  GLenum attachment,
                                  GLuint &outTextureHandle, GLuint &outBufferHandle)
{
  TRE_ASSERT(w != 0 && h != 0);
  TRE_ASSERT(!isMultisampled || !isSamplable); // not implemented (possibe with GL_TEXTURE_2D_MULTISAMPLED)
  TRE_ASSERT(outTextureHandle == 0 && outBufferHandle == 0);

  if (!isMultisampled && isSamplable)
  {
    //create
    glGenTextures(1,&outTextureHandle);
    glBindTexture(GL_TEXTURE_2D,outTextureHandle);
    if (isHDR) glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F,w,h,0,GL_RGBA,GL_FLOAT,nullptr);
    else       glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA   ,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR); //tmp ?
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR); //tmp ?
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D,0);
    //bind
    glFramebufferTexture2D(GL_FRAMEBUFFER,attachment,GL_TEXTURE_2D,outTextureHandle,0);
  }
  else
  {
    //create
    glGenRenderbuffers(1,&outBufferHandle);
    glBindRenderbuffer(GL_RENDERBUFFER,outBufferHandle);
    if (isMultisampled)
    {
      if (isHDR) glRenderbufferStorageMultisample(GL_RENDERBUFFER,4,GL_RGBA16F,w,h);
      else       glRenderbufferStorageMultisample(GL_RENDERBUFFER,4,GL_RGBA8  ,w,h);
    }
    else
    {
      if (isHDR) glRenderbufferStorage(GL_RENDERBUFFER,GL_RGBA16F,w,h);
      else       glRenderbufferStorage(GL_RENDERBUFFER,GL_RGBA8  ,w,h);
    }
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    // bind
    glFramebufferRenderbuffer(GL_FRAMEBUFFER,attachment,GL_RENDERBUFFER,outBufferHandle);
  }

  IsOpenGLok("createColorAttachment");
}

// ----------------------------------------------------------------------------

static void createDepthAttachment(int w, int h, int depthSize, bool isMultisampled, bool isSamplable,
                                  GLuint &outTextureHandle, GLuint &outBufferHandle)
{
  TRE_ASSERT(w != 0 && h != 0);
  TRE_ASSERT(depthSize == 16 || depthSize == 24 || depthSize == 32);
  TRE_ASSERT(!isMultisampled || !isSamplable);
  TRE_ASSERT(outTextureHandle == 0 && outBufferHandle == 0);

  if (!isMultisampled && isSamplable)
  {
    //create
    glGenTextures(1,&outTextureHandle);
    glBindTexture(GL_TEXTURE_2D,outTextureHandle);
    if      (depthSize == 16) glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT16 ,w,h,0,GL_DEPTH_COMPONENT,GL_UNSIGNED_SHORT,nullptr);
    else if (depthSize == 24) glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT24 ,w,h,0,GL_DEPTH_COMPONENT,GL_UNSIGNED_INT,nullptr);
    else if (depthSize == 32) glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT32F,w,h,0,GL_DEPTH_COMPONENT,GL_FLOAT,nullptr);

    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);

#ifndef TRE_OPENGL_ES
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    float borderColor[] = { 1.0f, 1.0f, 1.0f, 1.0f };
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, borderColor);
#else // no border on OpenGL ES
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
#endif

    glBindTexture(GL_TEXTURE_2D,0);

    //bind
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,outTextureHandle,0);
  }
  else
  {
    //create
    glGenRenderbuffers(1,&outBufferHandle);
    glBindRenderbuffer(GL_RENDERBUFFER,outBufferHandle);
    GLenum depthFormat = 0;
    if      (depthSize == 16) depthFormat = GL_DEPTH_COMPONENT16;
    else if (depthSize == 24) depthFormat = GL_DEPTH_COMPONENT24;
    else if (depthSize == 32) depthFormat = GL_DEPTH_COMPONENT32F;
    if (isMultisampled) glRenderbufferStorageMultisample(GL_RENDERBUFFER,4,depthFormat,w,h);
    else                glRenderbufferStorage(GL_RENDERBUFFER,depthFormat,w,h);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    //bind
    glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,outBufferHandle);
  }

  IsOpenGLok("createDepthAttachment");
}

// ----------------------------------------------------------------------------

static void clearAttachment(GLuint &outTextureHandle, GLuint &outBufferHandle)
{
  if (outTextureHandle != 0) glDeleteTextures(1, &outTextureHandle);
  outTextureHandle = 0;

  if (outBufferHandle != 0) glDeleteRenderbuffers(1, &outBufferHandle);
  outBufferHandle = 0;
}

// ============================================================================

bool renderTarget::load(const int pwidth, const int pheigth)
{
  TRE_ASSERT(m_drawFBO == 0);
  TRE_ASSERT(pwidth != 0 && pheigth != 0);

  if (isMultisampled() && kMaxMultiSampling == 0)
  {
    glGetIntegerv(GL_MAX_SAMPLES, &kMaxMultiSampling);
    TRE_LOG("GL_MAX_SAMPLES = " << kMaxMultiSampling);
    TRE_ASSERT(kMaxMultiSampling >= 4);
  }
  if (hasDepth() && kNativeDepthSize == 0)
  {
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_DEPTH, GL_FRAMEBUFFER_ATTACHMENT_DEPTH_SIZE, &kNativeDepthSize);
    TRE_LOG("GL_FRAMEBUFFER_ATTACHMENT_DEPTH_SIZE = " << kNativeDepthSize);
    TRE_ASSERT(kNativeDepthSize == 16 || kNativeDepthSize == 24 || kNativeDepthSize == 32);
  }

  // create frame buffer object
  glGenFramebuffers(1,&m_drawFBO);

  return resize(pwidth, pheigth);
}

// ----------------------------------------------------------------------------

bool renderTarget::resize(const int pwidth, const int pheigth)
{
  if (pwidth == m_w && pheigth == m_h) return true;
  if (m_drawFBO == 0) return true; // not loaded yet, just return.

  m_w = pwidth;
  m_h = pheigth;

  // clear previous attachments

  clearAttachment(m_colorhandle, m_colorbuffer);
  clearAttachment(m_depthhandle, m_depthbuffer);

  // bind

  glBindFramebuffer(GL_FRAMEBUFFER, m_drawFBO);

  // color0-attachment point

  if (hasColor())
  {
    createColorAttachment(m_w, m_h, isHDR(), isMultisampled(), (m_flags & RT_COLOR_SAMPLABLE) != 0,
                          GL_COLOR_ATTACHMENT0,
                          m_colorhandle, m_colorbuffer);
  }
  else
  {
    const GLenum drawBufs[1] = {GL_NONE};
    glDrawBuffers(1, drawBufs);
    //glReadBuffer(GL_NONE);
    IsOpenGLok("createColorAttachment (no color)");
  }

  // depth-attachment point

  if (hasDepth())
  {
    int dsize = 24;
    if (!hasColor()) dsize = 32; // high precision if no color
    if (isNativeDepth()) dsize = kNativeDepthSize;
    createDepthAttachment(m_w, m_h, dsize, isMultisampled(), (m_flags & RT_DEPTH_SAMPLABLE) != 0,
                          m_depthhandle, m_depthbuffer);
  }
  else
  {
    // nothing
    IsOpenGLok("createDepthAttachment (no depth)");
  }

  // check

  bool myframebufferstatus = true;
  GLenum glstatus = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  if (glstatus != GL_FRAMEBUFFER_COMPLETE)
  {
    TRE_LOG("[Debug] Error when creating frame-buffer " << m_drawFBO);
    if      (glstatus==GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT)         { TRE_LOG("(GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT returned)");         }
    else if (glstatus==GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER)        { TRE_LOG("(GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER returned)");        }
    else if (glstatus==GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT) { TRE_LOG("(GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT returned)"); }
    else if (glstatus==GL_FRAMEBUFFER_UNSUPPORTED)                   { TRE_LOG("(GL_FRAMEBUFFER_UNSUPPORTED returned)");                   }
    myframebufferstatus=false;
  }

#ifdef TRE_DEBUG
  if (hasDepth())
  {
    int depthSize = 0;
    glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER,  GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_DEPTH_SIZE, &depthSize);
    TRE_LOG("FBO: Depth attachment is " << depthSize << " bits.");
  }
#endif

  glBindFramebuffer(GL_FRAMEBUFFER,0);

  // end

  TRE_LOG("FBO created " << (myframebufferstatus ? "" : "[ERROR] ") << "(ID=" << m_drawFBO << ", w=" << m_w << ", h=" << m_h << (isMultisampled() ? " [multisampled:x4]" : "" ) <<
          (hasColor() ? " [Color-0" : " [No-Color" ) << (isHDR() ? " HDR" : "" ) << ((m_flags & RT_COLOR_SAMPLABLE) ? " Sampl." : "" ) << "]" <<
          (hasDepth() ? " [Depth" : " [No-Depth" ) << ((m_flags & RT_DEPTH_SAMPLABLE) ? " Sampl." : "" ) << "])");

  myframebufferstatus &= IsOpenGLok("renderTarget::resize");

  return myframebufferstatus;
}

// ----------------------------------------------------------------------------

void renderTarget::clear()
{
  if (m_drawFBO !=0 ) glDeleteFramebuffers(1,&m_drawFBO);
  m_drawFBO = 0;

  clearAttachment(m_colorhandle, m_colorbuffer);
  clearAttachment(m_depthhandle, m_depthbuffer);
}

// ----------------------------------------------------------------------------

void renderTarget::bindForWritting() const
{
  TRE_ASSERT(m_drawFBO != 0);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_drawFBO);
  glViewport(0, 0, m_w, m_h);
}

// ----------------------------------------------------------------------------

void renderTarget::bindForReading() const
{
  TRE_ASSERT(m_drawFBO != 0);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, m_drawFBO);
}

// ----------------------------------------------------------------------------

void renderTarget::resolve(const int outwidth, const int outheigth, const bool withDepth) const
{
  TRE_ASSERT(m_drawFBO != 0);
  TRE_ASSERT(!isHDR()); // glBlitFramebuffer: buffer (color) must have same format.
  TRE_ASSERT(!withDepth || isNativeDepth());  // glBlitFramebuffer: buffer (depth) must have same format.

  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, m_drawFBO);

  const GLbitfield blitMask = (hasColor() ? GL_COLOR_BUFFER_BIT : 0) | (hasDepth() && withDepth ? GL_DEPTH_BUFFER_BIT : 0);

  glBlitFramebuffer(0, 0, m_w, m_h, 0, 0, outwidth, outheigth, blitMask, GL_NEAREST);
  IsOpenGLok("renderTarget::resolve to screen");
}

// ----------------------------------------------------------------------------

void renderTarget::resolve(renderTarget &targetFBO) const
{
  TRE_ASSERT(m_drawFBO != 0);
  TRE_ASSERT(isMultisampled() || !targetFBO.isMultisampled());
  TRE_ASSERT(isHDR() == targetFBO.isHDR()); // glBlitFramebuffer: buffer(color) must have same format.

  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, targetFBO.m_drawFBO);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, m_drawFBO);

  const GLbitfield blitMask = (hasColor() ? GL_COLOR_BUFFER_BIT : 0) | (hasDepth() ? GL_DEPTH_BUFFER_BIT : 0);

  glBlitFramebuffer(0, 0, m_w, m_h, 0, 0, targetFBO.w(), targetFBO.h(), blitMask, GL_NEAREST);
  IsOpenGLok("renderTarget::resolve to FBO");
}

// ============================================================================

void renderTarget_ShadowMap::computeUBO_forMap(shader::s_UBOdata_sunLight & uboLight, unsigned shadowIndex, float biasFactor /* = 1.f */, float nearOffset /* = 0.f */, unsigned occluderGroup /* = 0 */)
{
  TRE_ASSERT(m_w>=m_h); // just a matter of implementation
  TRE_ASSERT(glm::length(uboLight.direction)>0.001f);

  // Build the view-matrix (look-at)
  glm::vec3 eZ = - glm::normalize(uboLight.direction);

  glm::vec3 eX = glm::cross(glm::vec3(0.f,0.f,-1.f), eZ);
  if (glm::length(eX)<0.001f) eX = glm::cross(glm::vec3(0.f,1.f,0.f), eZ);
  eX = glm::normalize(eX);

  glm::vec3 eY = glm::cross(eZ, eX);
  TRE_ASSERT(glm::length(eY)>=0.001f);
  eY = glm::normalize(eY);

  //TRE_LOG(" eX = " << eX.x << " " << eX.y << " " << eX.z);
  //TRE_LOG(" eY = " << eY.x << " " << eY.y << " " << eY.z);
  //TRE_LOG(" eZ = " << eZ.x << " " << eZ.y << " " << eZ.z);

  m_mView[0] = glm::vec4(eX, 0.f);
  m_mView[1] = glm::vec4(eY, 0.f);
  m_mView[2] = glm::vec4(eZ, 0.f);
  m_mView[3] = glm::vec4(0.f,0.f,0.f,1.f);
  m_mView = glm::transpose(m_mView);

  // find the best rotation (along new Z-axis "eZ") TODO
  //glm::mat4 testrot = glm::mat4(1.f);
  //testrot[0][0] = cos; testrot[0][1] =-sin;
  //testrot[1][0] = sin; testrot[1][1] = cos;
  //mView = testrot * mView;

  s_boundbox sceneProj = m_sceneBox.transform(m_mView);

#if 0
  TRE_LOG(" sceneBox  " << " x=[" << sceneBox.m_min.x  << "," << sceneBox.m_max.x  << "]"
                        << " y=[" << sceneBox.m_min.y  << "," << sceneBox.m_max.y  << "]"
                        << " z=[" << sceneBox.m_min.z  << "," << sceneBox.m_max.z  << "]");
  TRE_LOG(" sceneProj " << " x=[" << sceneProj.m_min.x << "," << sceneProj.m_max.x << "]"
                        << " y=[" << sceneProj.m_min.y << "," << sceneProj.m_max.y << "]"
                        << " z=[" << sceneProj.m_min.z << "," << sceneProj.m_max.z << "]");
#endif

  // fit the view to the clip-space

  m_mView[3] = glm::vec4(-sceneProj.center(),1.f);

  const glm::vec3 viewExtend = sceneProj.extend();
  TRE_ASSERT(viewExtend.x >= 0.f);
  TRE_ASSERT(viewExtend.y >= 0.f);
  TRE_ASSERT(viewExtend.z >= 0.f);
  const float scaleX = (viewExtend.x > 0.001f) ? 2.f/viewExtend.x : 2.f/0.001f;
  const float scaleY = (viewExtend.y > 0.001f) ? 2.f/viewExtend.y : 2.f/0.001f;
  const float scaleZ = (viewExtend.z > 0.001f) ? 2.f/viewExtend.z : 2.f/0.001f;

  glm::mat4 mscale = glm::mat4(1.f);
  mscale[0][0] = scaleX;
  mscale[1][1] = scaleY;
  mscale[2][2] = scaleZ;

  m_mView = mscale * m_mView;

  tre::compute3DOrthoProjection(m_mProj, 1.1f, 1.1f, -1.1f + nearOffset * scaleZ, 1.1f);

  uboLight.mPV[shadowIndex] = m_mProj * m_mView;
  uboLight.mapInvDimension[shadowIndex] = glm::vec4(1.f / m_w, 1.f / m_h, biasFactor, float(occluderGroup));
  uboLight.mapBoxUVNF[shadowIndex] = glm::vec4(viewExtend.x, viewExtend.y, sceneProj.m_min.z, sceneProj.m_max.z);
}

// ============================================================================

bool renderTarget_CubeMap::load(const int texSize)
{
  TRE_ASSERT(m_drawFBO == 0);

  m_w = texSize;
  m_h = texSize;

  // create frame buffer object
  glGenFramebuffers(1,&m_drawFBO);
  glBindFramebuffer(GL_FRAMEBUFFER,m_drawFBO);

  const GLenum drawBufs[1] = {GL_NONE};
  glDrawBuffers(1, drawBufs);
  //glReadBuffer(GL_NONE);

  glBindFramebuffer(GL_FRAMEBUFFER,0);

  // no-check

  // create a cube-map texture (depth)
  glGenTextures(1, &m_depthhandle);
  glBindTexture(GL_TEXTURE_CUBE_MAP, m_depthhandle);
  glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_WRAP_R,GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
  glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_MAG_FILTER,GL_LINEAR);

  for (unsigned iface=0; iface<6; ++iface)
    glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + iface, 0, GL_DEPTH_COMPONENT32F, m_w, m_h, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);

  glBindTexture(GL_TEXTURE_CUBE_MAP, 0);

  // end

  TRE_LOG("FBO created (ID=" << m_drawFBO << ", w=" << m_w << ", h=" << m_h << " [Depth Cube])");

  IsOpenGLok("renderTarget_CubeMap::load");

  return true;
}

// ----------------------------------------------------------------------------

void renderTarget_CubeMap::clear()
{
  if (m_drawFBO!=0)     glDeleteFramebuffers(1,&m_drawFBO);
  m_drawFBO=0;
  if (m_depthhandle!=0) glDeleteTextures(1,&m_depthhandle);
  m_depthhandle=0;
}

// ----------------------------------------------------------------------------

void renderTarget_CubeMap::bindForWritting(GLenum cubeFace) const
{
  TRE_ASSERT(m_drawFBO != 0);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_drawFBO);
  glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, cubeFace, m_depthhandle, 0);
}

// ----------------------------------------------------------------------------

void renderTarget_CubeMap::bindForReading(GLenum cubeFace) const
{
  TRE_ASSERT(m_drawFBO != 0);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, m_drawFBO);
  glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, cubeFace, m_depthhandle, 0);
}

// ----------------------------------------------------------------------------

void renderTarget_CubeMap::computeMViews()
{
  const glm::vec4 axisX = glm::vec4(1.f, 0.f, 0.f, 0.f);
  const glm::vec4 axisY = glm::vec4(0.f, 1.f, 0.f, 0.f);
  const glm::vec4 axisZ = glm::vec4(0.f, 0.f, 1.f, 0.f);
  const glm::vec4 axisW = glm::vec4(0.f, 0.f, 0.f, 1.f);

  // Coordinate system of cube-map is left-handed. Camera towards '-Z'.
  m_mViewes[0] = glm::translate(glm::mat4( -axisZ, -axisY, -axisX, axisW), -m_cubeCenter); // +X
  m_mViewes[1] = glm::translate(glm::mat4(  axisZ, -axisY,  axisX, axisW), -m_cubeCenter); // -X
  m_mViewes[2] = glm::translate(glm::mat4(  axisX, -axisZ, -axisY, axisW), -m_cubeCenter); // +Y
  m_mViewes[3] = glm::translate(glm::mat4(  axisX,  axisZ, -axisY, axisW), -m_cubeCenter); // -Y
  m_mViewes[4] = glm::translate(glm::mat4(  axisX, -axisY, -axisZ, axisW), -m_cubeCenter); // +Z
  m_mViewes[5] = glm::translate(glm::mat4( -axisX, -axisY,  axisZ, axisW), -m_cubeCenter); // -Z
}

// ============================================================================

bool renderTarget_GBuffer::load(const int pwidth, const int pheigth)
{
  TRE_ASSERT(m_drawFBO == 0);

  // create frame buffer object
  glGenFramebuffers(1,&m_drawFBO);

  return resize(pwidth, pheigth);
}

// ----------------------------------------------------------------------------

bool renderTarget_GBuffer::resize(const int pwidth, const int pheigth)
{
  TRE_ASSERT(m_drawFBO != 0);

  if (pwidth == m_w && pheigth == m_h) return true;

  m_w = pwidth;
  m_h = pheigth;

  glBindFramebuffer(GL_FRAMEBUFFER,m_drawFBO);

  GLuint dummy = 0;

  // textures (rgba - floats)
  glGenTextures(GBUFFER_NUM,m_colorhandles);
  GLenum  drawBuffersList[GBUFFER_NUM];

  for (unsigned iT = 0; iT < GBUFFER_NUM; ++iT)
  {
    createColorAttachment(m_w, m_h, m_isHDR || (iT != 0), false, true, GL_COLOR_ATTACHMENT0 + iT, m_colorhandles[iT], dummy);

    drawBuffersList[iT] = GL_COLOR_ATTACHMENT0 + iT;
  }

  glDrawBuffers(GBUFFER_NUM, drawBuffersList);

  // depth (float)
  {
    createDepthAttachment(m_w, m_h, 32, false, true, m_depthhandle, dummy);
  }

  // check
  bool myframebufferstatus = true;
  GLenum glstatus = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  if (glstatus != GL_FRAMEBUFFER_COMPLETE)
  {
    TRE_LOG("[Debug] Error when creating frame-buffer " << m_drawFBO);
    if      (glstatus==GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT)         { TRE_LOG("(GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT returned)");         }
    else if (glstatus==GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER)        { TRE_LOG("(GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER returned)");        }
    else if (glstatus==GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT) { TRE_LOG("(GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT returned)"); }
    else if (glstatus==GL_FRAMEBUFFER_UNSUPPORTED)                   { TRE_LOG("(GL_FRAMEBUFFER_UNSUPPORTED returned)");                   }
    myframebufferstatus=false;
  }

  // end
  glBindFramebuffer(GL_FRAMEBUFFER,0);

  TRE_LOG("FBO created " << (myframebufferstatus ? "" : "[ERROR] ") << "(ID=" << m_drawFBO << ", w=" << m_w << ", h=" << m_h << " [G-BUFFER]" << (isHDR() ? " [HDR]" : "") << ")");

  return myframebufferstatus;
}

// ----------------------------------------------------------------------------

void renderTarget_GBuffer::clear()
{
  if (m_drawFBO != 0) glDeleteFramebuffers(1, &m_drawFBO);
  m_drawFBO = 0;

  glDeleteTextures(GBUFFER_NUM, m_colorhandles);
  memset(m_colorhandles, 0, sizeof(m_colorhandles));

  if (m_depthhandle!=0) glDeleteTextures(1, &m_depthhandle);
  m_depthhandle=0;
}

// ----------------------------------------------------------------------------

void renderTarget_GBuffer::bindForWritting() const
{
  TRE_ASSERT(m_drawFBO != 0);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_drawFBO);
  glViewport(0, 0, m_w, m_h);
}

// ----------------------------------------------------------------------------

void renderTarget_GBuffer::bindForReading() const
{
  TRE_ASSERT(m_drawFBO != 0);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, m_drawFBO);
}

// ============================================================================

static const char * SourcePostProcess_FragMain_BlurDownPass =
"// uniColor = {alpha, offset, ceiling, brightOnly}\n"
"// AtlasInvDim = {1/src-width, 1/src-height}\n"
"const vec3 grayFactors = vec3(0.2125f, 0.7154f, 0.0721f);\n"
"void main()\n"
"{\n"
"  vec2 uv = pixelPositionClipspace.xy * 0.5f + 0.5f;\n"
"  if (uniColor.w != 0.f) // bright only \n"
"  {\n"
"    vec3 colorORIGIN = texture(TexDiffuse, uv).xyz;\n"
"    float gray = dot(colorORIGIN, grayFactors);\n"
"    float x = max(gray - uniColor.y, 0.f);\n"
"    float xx = x * x;\n"
"    float factor = xx / (uniColor.x + xx) / (1.f + gray / uniColor.z);\n"
"    color.xyz = factor * colorORIGIN;\n"
"    color.w = 1.f;\n"
"  }\n"
"  else // downsample with Gaussian filter\n"
"  {\n"
"    float x = AtlasInvDim.x;\n"
"    float y = AtlasInvDim.y;\n"
"    vec3 a = texture(TexDiffuse, vec2(uv.x - 2.f*x, uv.y + 2.f*y)).rgb;\n"
"    vec3 b = texture(TexDiffuse, vec2(uv.x,         uv.y + 2.f*y)).rgb;\n"
"    vec3 c = texture(TexDiffuse, vec2(uv.x + 2.f*x, uv.y + 2.f*y)).rgb;\n"
"    vec3 d = texture(TexDiffuse, vec2(uv.x - 2.f*x, uv.y        )).rgb;\n"
"    vec3 e = texture(TexDiffuse, vec2(uv.x,         uv.y        )).rgb;\n"
"    vec3 f = texture(TexDiffuse, vec2(uv.x + 2.f*x, uv.y        )).rgb;\n"
"    vec3 g = texture(TexDiffuse, vec2(uv.x - 2.f*x, uv.y - 2.f*y)).rgb;\n"
"    vec3 h = texture(TexDiffuse, vec2(uv.x,         uv.y - 2.f*y)).rgb;\n"
"    vec3 i = texture(TexDiffuse, vec2(uv.x + 2.f*x, uv.y - 2.f*y)).rgb;\n"
"    vec3 j = texture(TexDiffuse, vec2(uv.x - x    , uv.y +     y)).rgb;\n"
"    vec3 k = texture(TexDiffuse, vec2(uv.x + x    , uv.y +     y)).rgb;\n"
"    vec3 l = texture(TexDiffuse, vec2(uv.x - x    , uv.y -     y)).rgb;\n"
"    vec3 m = texture(TexDiffuse, vec2(uv.x + x    , uv.y -     y)).rgb;\n"
"    color.xyz  = e         * 0.125;\n"
"    color.xyz += (a+c+g+i) * 0.03125;\n"
"    color.xyz += (b+d+f+h) * 0.0625;\n"
"    color.xyz += (j+k+l+m) * 0.125;\n"
"    color.w = 1.f;\n"
"  }\n"
"}\n";

static const char * SourcePostProcess_FragMain_BlurUpPass =
"// uniColor = { radiusH, ., combineStrength, withCombine}\n"
"// AtlasInvDim = {1/src-width, 1/src-height}\n"
"void main()\n"
"{\n"
"  vec2 uv = pixelPositionClipspace.xy * 0.5f + 0.5f;\n"
"  float x = uniColor.x * 2. * AtlasInvDim.y;\n"
"  float y = uniColor.x * 2. * AtlasInvDim.y;\n"
"  // Use a 3x3 kernel around the center pixel e\n"
"  vec3 a = texture(TexDiffuse, vec2(uv.x - x, uv.y + y)).rgb;\n"
"  vec3 b = texture(TexDiffuse, vec2(uv.x,     uv.y + y)).rgb;\n"
"  vec3 c = texture(TexDiffuse, vec2(uv.x + x, uv.y + y)).rgb;\n"
"  vec3 d = texture(TexDiffuse, vec2(uv.x - x, uv.y    )).rgb;\n"
"  vec3 e = texture(TexDiffuse, vec2(uv.x,     uv.y    )).rgb;\n"
"  vec3 f = texture(TexDiffuse, vec2(uv.x + x, uv.y    )).rgb;\n"
"  vec3 g = texture(TexDiffuse, vec2(uv.x - x, uv.y - y)).rgb;\n"
"  vec3 h = texture(TexDiffuse, vec2(uv.x,     uv.y - y)).rgb;\n"
"  vec3 i = texture(TexDiffuse, vec2(uv.x + x, uv.y - y)).rgb;\n"
"  color.xyz  = e         * (4./16.)\n;"
"  color.xyz += (b+d+f+h) * (2./16.)\n;"
"  color.xyz += (a+c+g+i) * (1./16.)\n;"
"  color.xyz *= 0.8f; // SRC color multiplyer (half-resolution)\n"
"  color.w    = 0.3f; // DST color multiplyer (current-resolution)\n"
"  if (uniColor.w != 0.f)\n"
"  {\n"
"    color *= uniColor.z;\n"
"    color.xyz += texture(TexDiffuseB, uv).rgb;\n"
"  }\n"
"}\n";

// ----------------------------------------------------------------------------

bool postFX_Blur::load(const int pwidth, const int pheigth)
{
  bool status = true;

  TRE_ASSERT(m_Npass == m_renderDownsample.size());
  TRE_ASSERT(std::pow(2,m_renderDownsample.size()) < pwidth);
  TRE_ASSERT(std::pow(2,m_renderDownsample.size()) < pheigth);
  // Load downsampling FBOs
  glm::ivec2 dim = glm::ivec2(pwidth, pheigth);
  for (unsigned i = 0; i < m_Npass; ++i)
  {
    status &= m_renderDownsample[i].load(dim.x, dim.y);
    dim /= 2;
  }

  // Shaders
  shader::s_layout shaderLayout(shader::PRGM_2D, shader::PRGM_FULLSCREEN);
  shaderLayout.hasSMP_Diffuse = true;
  shaderLayout.hasOUT_Color0 = true;
  shaderLayout.hasUNI_uniColor = true; // to pass info data (4 floats)
  shaderLayout.hasUNI_AtlasInvDim = true; // to pass texture dimension (2 floats)
  status &= m_shaderDownPass.loadCustomShader(shaderLayout, SourcePostProcess_FragMain_BlurDownPass, "PostProcess_Blur_DownPass");

  shaderLayout.hasSMP_DiffuseB = true;
  status &= m_shaderUpPass.loadCustomShader(shaderLayout, SourcePostProcess_FragMain_BlurUpPass, "PostProcess_Blur_UpPass");

  // VAO
  status &= loadVaoEmpty();

  return status;
}

// ----------------------------------------------------------------------------

bool postFX_Blur::resize(const int pwidth, const int pheigth)
{
  TRE_ASSERT(m_Npass == m_renderDownsample.size());
  TRE_ASSERT(std::pow(2,m_renderDownsample.size()) < pwidth);
  TRE_ASSERT(std::pow(2,m_renderDownsample.size()) < pheigth);
  glm::ivec2 dim = glm::ivec2(pwidth, pheigth);
  for (unsigned i = 0; i < m_Npass; ++i)
  {
    if (!m_renderDownsample[i].resize(dim.x, dim.y)) return false;
    dim /= 2;
  }
  return true;
}

// ----------------------------------------------------------------------------

void postFX_Blur::clear()
{
  // FBOs
  for (renderTarget & curFBO : m_renderDownsample) curFBO.clear();
  // Shaders
  m_shaderDownPass.clearShader();
  m_shaderUpPass.clearShader();
  // VAO
  clearVaoEmpty();
}

// ----------------------------------------------------------------------------

void postFX_Blur::processBlur(GLuint inputTextureHandle, const bool withFinalCombine)
{
  TRE_ASSERT(m_Npass > 0);

  glDisable(GL_DEPTH_TEST);

  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, inputTextureHandle);

  TRE_ASSERT(vaoEmpty != 0);
  glBindVertexArray(vaoEmpty);

  // Bright-pass
  glDisable(GL_BLEND);
  {
    m_renderDownsample[0].bindForWritting();

    glUseProgram(m_shaderDownPass.m_drawProgram);
    glUniform1i(m_shaderDownPass.getUniformLocation(tre::shader::TexDiffuse),0);
    glUniform4f(m_shaderDownPass.getUniformLocation(tre::shader::uniColor), m_brightAlpha, m_brightOffset, m_brightCeiling, 1.f);
    glUniform2f(m_shaderDownPass.getUniformLocation(tre::shader::AtlasInvDim), 0.f, 0.f); // not used in the bright-pass
    glDrawArrays(GL_TRIANGLES, 0, 3);
  }

  // Down-pass
  if (m_Npass > 1)
  {
    glActiveTexture(GL_TEXTURE1);

    glUniform1i(m_shaderDownPass.getUniformLocation(tre::shader::TexDiffuse),1);
    glUniform4f(m_shaderDownPass.getUniformLocation(tre::shader::uniColor), 0.f, 0.f, 0.f, 0.f);

    for (unsigned ipass=1;ipass < m_Npass;++ipass)
    {
      m_renderDownsample[ipass].bindForWritting();
      glBindTexture(GL_TEXTURE_2D,m_renderDownsample[ipass-1].colorHandle());
      glUniform2f(m_shaderDownPass.getUniformLocation(tre::shader::AtlasInvDim), 1.f / m_renderDownsample[ipass-1].w(), 1.f / m_renderDownsample[ipass-1].h());
      glDrawArrays(GL_TRIANGLES, 0, 3);
    }
  }

  // Up-pass
  glEnable(GL_BLEND);
  glBlendFunc(GL_ONE, GL_SRC_ALPHA); // Allow to pre-multiply always present color by the output alpha.
  {
    glUseProgram(m_shaderUpPass.m_drawProgram);
    glUniform1i(m_shaderUpPass.getUniformLocation(tre::shader::TexDiffuse),1);
    glUniform1i(m_shaderUpPass.getUniformLocation(tre::shader::TexDiffuseB),0);

    for (unsigned ipass = m_Npass; ipass-- != 1;)
    {
      m_renderDownsample[ipass - 1].bindForWritting();
      glBindTexture(GL_TEXTURE_2D,m_renderDownsample[ipass].colorHandle());

      const bool combineWithInput = (withFinalCombine && ipass == 1);

      glUniform4f(m_shaderUpPass.getUniformLocation(tre::shader::uniColor), 1.f, 0.f, m_combineStrength, combineWithInput ? 1.f : 0.f);
      glUniform2f(m_shaderUpPass.getUniformLocation(tre::shader::AtlasInvDim), 1.f / m_renderDownsample[ipass].w(), 1.f / m_renderDownsample[ipass].h());
      glDrawArrays(GL_TRIANGLES, 0, 3);
    }
  }

  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); // restore the default blending function.
}

// ============================================================================

static const char * SourcePostProcess_FragMain_AO =
"// uniColor = { near, far, invProj00, invProj11 }\n"
"// AtlasInvDim = {1/src-width, 1/src-height}\n"
"uniform vec4 params;\n"
"float noise2D(vec2 uv)\n"
"{\n"
"  return fract(sin(dot(uv,vec2(12.9898,78.233))) * 43758.5453123);\n"
"}\n"
"float linearDepth(float inDepth)\n"
"{\n"
"  float n = uniColor.x;\n"
"  float f = uniColor.y;\n"
"  return n * f / (f + inDepth * (n - f));\n"
"}\n"
"vec3 getViewRay(vec2 uv) // in OpenGL view-space (with Z backward)\n"
"{\n"
"  float n = uniColor.x;\n"
"  float f = uniColor.y;\n"
"  float invProj00 = uniColor.z;\n"
"  float invProj11 = uniColor.w;\n"
"  vec4 temp = vec4(invProj00 * (uv.x * 2. - 1.), invProj11 * (uv.y * 2. - 1.), -1.f, 1.f / n);\n"
"  vec3 ret = temp.xyz; //normalize(temp.xyz / temp.w);\n"
"  ret /= (-ret.z);\n"
"  return ret;\n"
"}\n"
"const vec2  kSamples[8] = vec2[]( vec2(0.,1.), 5. * vec2(0.7071,0.7071), 2. * vec2(1.,0.), 3. * vec2(-0.7071,0.7071), 8. * vec2(-1.,0.), 6.f * vec2(-0.7071,-0.7071), 4. * vec2(0.,-1.), 10. * vec2(0.7071,-0.7071) );\n"
"\n"
"void main()\n"
"{\n"
"  vec2 uv = pixelPositionClipspace.xy * 0.5f + 0.5f;\n"
"  // Get the pixel view-space position:\n"
"  float zRaw = texture(TexDiffuse, uv).r;\n"
"  if (zRaw >= 1.) { color = vec4(1.,1.,1.,1.); return; }\n"
"  float zC = linearDepth(zRaw);\n"
"  vec3 posC = zC * getViewRay(uv);\n"
"\n"
"  float theta = 6.28 * noise2D(uv);\n"
"  float cost = cos(theta), sint = sin(theta);\n"
"  mat2  mrot = mat2(cost, sint, -sint, cost);\n"
"\n"
"  // Get the search radius:\n"
"  float R = params.x;\n"
"  float Rpx = clamp(R / (10. * AtlasInvDim.x * zC), 1., 10.);\n"
"  float Rtrue = Rpx * (10. * AtlasInvDim.x * zC);\n"
"  float occlusion = 0.;\n"
"\n"
"  if (params.w == 0.f) // SSAO method based on Crytek\n"
"  {\n"
"    vec3 nor = normalize(cross(dFdx(posC), dFdy(posC)));\n"
"    for (int is = 0; is < 8; ++is)\n"
"    {\n"
"      vec2 uvDelta = round((mrot * kSamples[is]) * Rpx) * AtlasInvDim;\n"
"      vec2 uvSample = uv + uvDelta;\n"
"      if (uvSample.x < 0.f || uvSample.x > 1.f) { uvDelta.x = -uvDelta.x; uvSample.x = uv.x + uvDelta.x; }\n"
"      if (uvSample.y < 0.f || uvSample.y > 1.f) { uvDelta.y = -uvDelta.y; uvSample.y = uv.y + uvDelta.y; }\n"
"      float depthRaw = texture(TexDiffuse, uvSample).r;\n"
"      if (depthRaw >= 1.) continue;\n"
"      float z = linearDepth(depthRaw);\n"
"      vec3 pos = z * getViewRay(uvSample);\n"
"\n"
"      vec3 dpos = pos - posC;\n"
"      float fade = clamp(1.5 - 0.8 * dot(dpos, dpos) / (Rtrue * Rtrue), 0., 1.);\n"
"      occlusion += 1./8. * max(dot(nor, dpos), 0.) / (0.001 + length(dpos)) * fade;\n"
"    }\n"
"  }\n"
"  else // if (params.w == 1.f) // HBAO method based on nvidias directX implementation\n"
"  {\n"
"    vec3 dPdu = dFdx(posC), dPdv = dFdy(posC);\n"
"    float Rtrue2 = Rtrue * Rtrue;\n"
"    for (int idir = 0; idir < 4; ++idir)\n"
"    {\n"
"      float thetaS = theta + (6.28/4.) * float(idir);\n"
"      vec2 uvIncr = vec2(cos(thetaS), sin(thetaS));\n"
"      vec3 T = uvIncr.x * dPdu + uvIncr.y * dPdv;\n"
"      float tanH = T.z / sqrt(dot(T.xy, T.xy)) + 0.1;\n"
"      float sinH = tanH / sqrt(tanH * tanH + 1.0);\n"
"      for (float ds = 2.; ds < 11.; ds += 3.)\n"
"      {\n"
"        vec2 uvSample = uv + round(uvIncr * (ds * Rpx)) * AtlasInvDim;\n"
"        if (uvSample.x < 0.f || uvSample.x > 1.f) break;\n"
"        if (uvSample.y < 0.f || uvSample.y > 1.f) break;\n"
"        float depthRaw = texture(TexDiffuse, uvSample).r;\n"
"        if (depthRaw >= 1.) continue;\n"
"        float z = linearDepth(depthRaw);\n"
"        vec3 pos = z * getViewRay(uvSample);\n"
"        float tanS = -(posC.z - pos.z) / sqrt(dot(pos.xy - posC.xy, pos.xy - posC.xy));\n"
"        float d2 = dot(pos - posC, pos - posC);\n"
"        if (d2 < Rtrue2 && tanS > tanH)\n"
"        {\n"
"          float sinS = tanS / sqrt(tanS * tanS + 1.0);\n"
"          occlusion += (1. - d2 / Rtrue2) * (sinS - sinH);\n"
"          tanH = tanS;\n"
"          sinH = sinS;\n"
"        }\n"
"      }\n"
"    }\n"
"    occlusion /= 4.;\n"
"  }\n"
"  float ao = pow(clamp(1. - occlusion * params.y, 0., 1.), params.z);\n"
"  color.xyz = vec3(ao, ao, ao);\n"
"  color.w = 1.f;\n"
"}\n";

bool postFX_AmbiantOcclusion::load(const int pwidth, const int pheigth)
{
  bool status = true;

  // FBOs
  status &= m_renderAOraw.load(pwidth, pheigth);
  status &= m_renderAOfinal.load(pwidth / 2, pheigth / 2);

  // Shaders
  {
    shader::s_layout shaderLayout(shader::PRGM_2D, shader::PRGM_FULLSCREEN);
    shaderLayout.hasSMP_Diffuse = true;
    shaderLayout.hasOUT_Color0 = true;
    shaderLayout.hasUNI_uniColor = true; // to pass projection-matrix data (4 floats)
    shaderLayout.hasUNI_AtlasInvDim = true; // to pass texture dimension (2 floats)
    status &= m_shaderAO.loadCustomShader(shaderLayout, SourcePostProcess_FragMain_AO, "PostProcess_AO");

    m_shaderAO_params = m_shaderAO.getUniformLocation("params");
  }

  {
    shader::s_layout shaderLayout(shader::PRGM_2D, shader::PRGM_FULLSCREEN);
    shaderLayout.hasSMP_Diffuse = true;
    shaderLayout.hasOUT_Color0 = true;
    shaderLayout.hasUNI_uniColor = true; // to pass blur parameters (4 floats)
    shaderLayout.hasUNI_AtlasInvDim = true; // to pass texture dimension (2 floats)
    status &= m_shaderBlur.loadCustomShader(shaderLayout, SourcePostProcess_FragMain_BlurDownPass, "PostProcess_Blur_DownPass");
  }

  // VAO
  status &= loadVaoEmpty();

  return status;
}

bool postFX_AmbiantOcclusion::resize(const int pwidth, const int pheigth)
{
  m_isAOValueCleared = false;
  return m_renderAOraw.resize(pwidth, pheigth) && m_renderAOfinal.resize(pwidth / 2, pheigth / 2);
}

void postFX_AmbiantOcclusion::clear()
{
  // FBOs
  m_renderAOraw.clear();
  m_renderAOfinal.clear();
  // Shaders
  m_shaderAO.clearShader();
  m_shaderBlur.clearShader();
  // VAO
  clearVaoEmpty();
}

void postFX_AmbiantOcclusion::process(GLuint depthTextureHandle, int depthTextureWidth, int depthTextureHeight, const glm::mat4 &matProj)
{
  TRE_ASSERT(depthTextureWidth == m_renderAOraw.w());
  TRE_ASSERT(depthTextureHeight == m_renderAOraw.h());

  const float invProj00 = 1.f / matProj[0][0];
  const float invProj11 = 1.f / matProj[1][1];
  const float near = matProj[3][2] / (matProj[2][2] - 1.f);
  const float far = matProj[3][2] / (matProj[2][2] + 1.f);
  // inverse(matProj) * vec4(u,v, p,q) = vec4(invProj00 * u, invProj11 * v, -q, p * (near-far)/(2 near far) + q * (near+far)/(2 near far));
  // inverse(matProj) * vec4(u,v, -1, 1) = vec4(invProj00 * u, invProj11 * v, -1, 1 / near);

  glDisable(GL_BLEND);

  glActiveTexture(GL_TEXTURE0);

  TRE_ASSERT(vaoEmpty != 0);
  glBindVertexArray(vaoEmpty);

  m_renderAOraw.bindForWritting();
  glUseProgram(m_shaderAO.m_drawProgram);
  glUniform1i(m_shaderAO.getUniformLocation(tre::shader::TexDiffuse),0);
  glUniform4f(m_shaderAO.getUniformLocation(tre::shader::uniColor), near, far, invProj00, invProj11);
  glUniform4fv(m_shaderAO_params, 1, glm::value_ptr(m_params));
  glUniform2f(m_shaderAO.getUniformLocation(tre::shader::AtlasInvDim), 1.f / float(depthTextureWidth), 1.f / float(depthTextureHeight));
  glBindTexture(GL_TEXTURE_2D, depthTextureHandle);
  glDrawArrays(GL_TRIANGLES, 0, 3);

  m_renderAOfinal.bindForWritting();
  glUseProgram(m_shaderBlur.m_drawProgram);
  glUniform1i(m_shaderBlur.getUniformLocation(tre::shader::TexDiffuse),0);
  glUniform4f(m_shaderBlur.getUniformLocation(tre::shader::uniColor), 0.f, 0.f, 0.f, 0.f);
  glUniform2f(m_shaderBlur.getUniformLocation(tre::shader::AtlasInvDim), 1.f / float(m_renderAOraw.w()), 1.f / float(m_renderAOraw.h()));
  glBindTexture(GL_TEXTURE_2D, m_renderAOraw.colorHandle());
  glDrawArrays(GL_TRIANGLES, 0, 3);

  m_isAOValueCleared = false;
}

void postFX_AmbiantOcclusion::bypass()
{
  if (m_isAOValueCleared) return;

  GLfloat bkColor[4];
  glGetFloatv(GL_COLOR_CLEAR_VALUE, bkColor);

  m_renderAOfinal.bindForWritting();
  glClearColor(1.f, 1.f, 1.f, 1.f);
  glClear(GL_COLOR_BUFFER_BIT);

  glClearColor(bkColor[0], bkColor[1], bkColor[2], bkColor[3]);

  m_isAOValueCleared = true;
}

// ============================================================================

static const char * SourcePostProcess_FragMain_ToneMapping =
"\n"
"uniform vec4 paramsToneMapping;\n"
"uniform vec4 paramsVignetting;\n"
"void main(){\n"
"  vec2 uv = pixelPositionClipspace.xy * 0.5f + 0.5f;\n"
"  vec3 colorORIGIN = texture(TexDiffuse,uv).rgb;\n"
"  vec3 colorMAPPED = 1.f - exp(-colorORIGIN * paramsToneMapping.x); // tone-mapping\n"
"  float greyIntensity = 0.2126 * colorMAPPED.r + 0.7152 * colorMAPPED.g + 0.0722 * colorMAPPED.b;\n"
"  vec3 colorSAT = clamp( greyIntensity + (colorMAPPED - greyIntensity) * (1.f + paramsToneMapping.z), vec3(0.f), vec3(1.f));\n"
"  float aspectRatio = AtlasInvDim.x / AtlasInvDim.y;\n"
"  vec2 uvFactor = aspectRatio > 1.f ? vec2(1.f / aspectRatio, 1.f) : vec2(1.f, aspectRatio);\n"
"  vec2 uvNormalized = 2.f * uvFactor * (uv - 0.5f);\n"
"  float normF = 2.f / max(paramsVignetting.z, 5.e-2f);\n"
"  float alpha = pow(pow(abs(uvNormalized.x),normF) + pow(abs(uvNormalized.y),normF), 1.f / normF) * (1.f - paramsVignetting.w * 0.2f);\n"
"  float cursor = min(pow(alpha, 1.f / (1.e-3f + paramsVignetting.w)), 1.f);\n"
"  float weightColor =  1.f - paramsVignetting.x * cursor;\n"
"  float weightDesat = 1.f - paramsVignetting.y * cursor;\n"
"  vec3 colorVIGN = weightColor * (weightDesat * colorSAT + (1.f - weightDesat) * greyIntensity) + (1.f - weightColor) * uniColor.xyz;\n"
"  if (paramsToneMapping.y != 1.f) colorVIGN = pow(colorVIGN, 1.f/paramsToneMapping.yyy); // gamma-correction\n"
"  color = vec4(colorVIGN, 1.f);\n"
"}\n";

// ----------------------------------------------------------------------------

bool postFX_ToneMapping::load()
{
  bool result = true;
  // Shaders
  shader::s_layout shaderLayout(shader::PRGM_2D, shader::PRGM_FULLSCREEN);
  shaderLayout.hasUNI_uniColor = true; // to pass vignetteColor
  shaderLayout.hasUNI_AtlasInvDim = true; // to pass texture dimension (2 floats)
  shaderLayout.hasSMP_Diffuse = true;
  shaderLayout.hasOUT_Color0 = true;
  result &= m_shaderToneMap.loadCustomShader(shaderLayout,SourcePostProcess_FragMain_ToneMapping,"PostProcess_ToneMapping");
  // Uniforms
  m_shaderToneMap_tparams = m_shaderToneMap.getUniformLocation("paramsToneMapping");
  m_shaderToneMap_vparams = m_shaderToneMap.getUniformLocation("paramsVignetting");
  // VAO
  result &= loadVaoEmpty();

  return result;
}

// ----------------------------------------------------------------------------

void postFX_ToneMapping::clear()
{
  // Shaders
  m_shaderToneMap.clearShader();
  // VAO
  clearVaoEmpty();
}

// ----------------------------------------------------------------------------

void postFX_ToneMapping::resolveToneMapping(GLuint inputTextureHandle, const int outwidth, const int outheigth)
{
  glDisable(GL_DEPTH_TEST);

  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
  glViewport(0, 0, outwidth, outheigth);

  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, inputTextureHandle);

  glUseProgram(m_shaderToneMap.m_drawProgram);
  glUniform1i(m_shaderToneMap.getUniformLocation(tre::shader::TexDiffuse),0);
  glUniform4fv(m_shaderToneMap_tparams, 1, glm::value_ptr(m_params));
  glUniform4fv(m_shaderToneMap_vparams, 1, glm::value_ptr(m_vignettingParams));
  glUniform4fv(m_shaderToneMap.getUniformLocation(tre::shader::uniColor), 1, glm::value_ptr(m_vignetteColor));
  glUniform2f(m_shaderToneMap.getUniformLocation(tre::shader::AtlasInvDim), float(outheigth), float(outwidth));

  TRE_ASSERT(vaoEmpty != 0);
  glBindVertexArray(vaoEmpty);
  glDrawArrays(GL_TRIANGLES, 0, 3);
}

// ----------------------------------------------------------------------------

void postFX_ToneMapping::resolveToneMapping(GLuint inputTextureHandle, renderTarget &targetFBO)
{
  glDisable(GL_DEPTH_TEST);

  targetFBO.bindForWritting();

  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, inputTextureHandle);

  glUseProgram(m_shaderToneMap.m_drawProgram);
  glUniform1i(m_shaderToneMap.getUniformLocation(tre::shader::TexDiffuse),0);
  glUniform4fv(m_shaderToneMap_tparams, 1, glm::value_ptr(m_params));
  glUniform4fv(m_shaderToneMap_vparams, 1, glm::value_ptr(m_vignettingParams));
  glUniform4fv(m_shaderToneMap.getUniformLocation(tre::shader::uniColor), 1, glm::value_ptr(m_vignetteColor));
  glUniform2f(m_shaderToneMap.getUniformLocation(tre::shader::AtlasInvDim), float(targetFBO.h()), float(targetFBO.w()));

  TRE_ASSERT(vaoEmpty != 0);
  glBindVertexArray(vaoEmpty);
  glDrawArrays(GL_TRIANGLES, 0, 3);
}

// ============================================================================

} // namespace

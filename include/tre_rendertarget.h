#pragma once

#include "tre_utils.h"
#include "tre_shader.h"

namespace tre {

// ============================================================================

/**
 * @brief This class handles the creation and usage of FBO (Frame Buffer Object).
 * It supports multisampled and HDR modes.
 */
class renderTarget
{
public:
  static const int RT_COLOR           = 0x1000;
  static const int RT_DEPTH           = 0x2000;
  static const int RT_COLOR_SAMPLABLE = 0x0100;
  static const int RT_DEPTH_SAMPLABLE = 0x0200;
  static const int RT_COLOR_HDR       = 0x0010;
  static const int RT_NATIVE_DEPTH    = 0x0020;
  static const int RT_MULTISAMPLED    = 0x0003;

  static const int RT_COLOR_AND_DEPTH = RT_COLOR | RT_DEPTH;
  static const int RT_SAMPLABLE       = RT_COLOR_SAMPLABLE | RT_DEPTH_SAMPLABLE;

  renderTarget(const int flags) : m_flags(flags) {}
  //renderTarget(const renderTarget &) = delete;
  ~renderTarget() { TRE_ASSERT(m_drawFBO == 0); }

  bool load(const int pwidth, const int pheigth);
  bool resize(const int pwidth, const int pheigth);
  void clear();

  void bindForWritting() const;
  void bindForReading() const;

  void resolve(const int outwidth, const int outheigth, const bool withDepth = false) const;
  void resolve(renderTarget & targetFBO) const;

  int w()               const { return m_w; }
  int h()               const { return m_h; }
  bool hasColor()       const { return (m_flags & RT_COLOR) != 0; }
  bool hasDepth()       const { return (m_flags & RT_DEPTH) != 0; }
  bool isHDR()          const { return (m_flags & RT_COLOR_HDR) != 0; }
  bool isNativeDepth()  const { return (m_flags & RT_NATIVE_DEPTH) != 0; }
  bool isMultisampled() const { return (m_flags & RT_MULTISAMPLED) != 0; }
  GLuint colorHandle()  const { TRE_ASSERT(m_colorhandle != 0); return m_colorhandle; }
  GLuint depthHandle()  const { TRE_ASSERT(m_depthhandle != 0); return m_depthhandle; }

protected:
  int     m_flags;
  GLsizei m_w = 0, m_h = 0;
  GLuint  m_drawFBO = 0;
  GLuint  m_colorhandle = 0, m_depthhandle = 0;
  GLuint  m_colorbuffer = 0, m_depthbuffer = 0;
};

// ============================================================================

/**
 * @brief This class extends the class renderTarget for shadow-map purpose.
 *
 */
class renderTarget_ShadowMap : public renderTarget
{
public:
  renderTarget_ShadowMap() : renderTarget(RT_DEPTH | RT_DEPTH_SAMPLABLE), m_sceneBox(1.f,1.f,1.f), m_direction(0.f,-1.f,0.f) {}
  ~renderTarget_ShadowMap() {}

  void setSceneBox(const s_boundbox &newbox) { m_sceneBox = newbox; }

  /// @brief Computes the UBO data for the shadow map
  /// @param biasFactor Bias used to avoid self-shadowing
  /// @param nearOffset Offset (in world-units) the near plane of the shadow-map projection (negative to offset towards the light source)
  /// @param occluderGroup Maps of the same group hold the same occluders, which are exclusive (the finest map wins - used for cascaded maps).
  ///                      Maps of different groups hold different occluders, which are combined.
  void computeUBO_forMap(shader::s_UBOdata_sunLight &uboLight, unsigned shadowIndex, float biasFactor = 1.f, float nearOffset = 0.f, unsigned occluderGroup = 0);

  const glm::mat4 &mProj() const { return m_mProj; }
  const glm::mat4 &mView() const { return m_mView; }

protected:
  s_boundbox m_sceneBox;
  glm::mat4  m_mProj;
  glm::mat4  m_mView;
  glm::vec3  m_direction;
};

// ============================================================================

/**
 * @brief This class provides render-targets and helpers for cube render-target
 * Note: for now, only for depth-map (shadow-map) purpose. So only depth-buffer is created, and no color-buffer.
 */
class renderTarget_CubeMap
{
public:
  renderTarget_CubeMap() { computeMViews(); }
  ~renderTarget_CubeMap() { TRE_ASSERT(m_drawFBO == 0); }

  bool load(const int texSize);
  void clear();

  void bindForWritting(GLenum cubeFace) const;
  void bindForReading(GLenum cubeFace) const;

  int w() const { return m_w; }
  int h() const { return m_h; }
  GLuint depthHandle() const { TRE_ASSERT(m_depthhandle != 0); return m_depthhandle; }

  const glm::mat4 &mView(GLenum cubeFace) const { return m_mViewes[cubeFace - GL_TEXTURE_CUBE_MAP_POSITIVE_X]; }

protected:

  void computeMViews();

  GLsizei       m_w,m_h;
  GLuint        m_drawFBO = 0;

  GLuint        m_depthhandle = 0; ///< cube-map texture.

  glm::mat4     m_mViewes[6];
  glm::vec3     m_cubeCenter = glm::vec3(0.f);
};

// ============================================================================

/**
 * @brief This class provides render-targets for a deferred-rendering.
 *
 */
class renderTarget_GBuffer
{
public:
  enum GBufferIndex { GBUFFERINDEX_DIFFUSE,
                      GBUFFERINDEX_NORMAL,
                      GBUFFERINDEX_MATERIAL,
                      GBUFFER_NUM };

  renderTarget_GBuffer(const bool hdr) : m_isHDR(hdr) {}
  ~renderTarget_GBuffer() {}

  bool load(const int pwidth, const int pheigth);
  bool resize(const int pwidth, const int pheigth);
  void clear();

  void bindForWritting() const;
  void bindForReading() const;

  int w() const { return m_w; }
  int h() const { return m_h; }
  bool isHDR() const { return m_isHDR; }
  GLuint colorHandle(GBufferIndex index) const { return m_colorhandles[index]; }
  GLuint depthHandle() const { return m_depthhandle; }

protected:

  bool    m_isHDR = false;
  GLsizei m_w = 0, m_h = 0;
  GLuint  m_drawFBO = 0;
  GLuint  m_colorhandles[GBUFFER_NUM];
  GLuint  m_depthhandle;
};

// ============================================================================

/**
 * @brief This class implements a blur post-FX.
 * The bright-pass function is such that the color is multiplied by: f(x) = x*x / (alpha + x*x) with x = max(gray(r,b,g) - offset, 0)
 * if the output-target is LDR, the color is scaled in [0,1] range. So x = max(r-offset,b-offset,g-offset,0)
 * if the output-target is HDR, the color is scaled. Here, x = gray(max(rgb-offset,0))
 */
class postFX_Blur
{
public:
  postFX_Blur(const unsigned NbrPass, const bool outHDR = false) :
      m_renderDownsample(NbrPass, {renderTarget::RT_COLOR | renderTarget::RT_COLOR_SAMPLABLE | (outHDR ? renderTarget::RT_COLOR_HDR : 0)}),
      m_brightAlpha(1.e-2f), m_brightOffset(outHDR ? 0.f : 0.6f), m_brightCeiling(20.f), m_combineStrength(0.2f),
      m_Npass(NbrPass), m_isOutHDR(outHDR)
    { TRE_ASSERT(m_Npass>0); }
  ~postFX_Blur() {}

  bool load(const int pwidth, const int pheigth);
  bool resize(const int pwidth, const int pheigth);
  void clear();

  void processBlur(GLuint inputTextureHandle, const bool withFinalCombine = true);
  GLuint get_blurTextureUnit(const std::size_t pass = 0) const { return m_renderDownsample[pass].colorHandle(); }
  const tre::renderTarget &get_blurRenderTarget(const std::size_t pass = 0) const { return m_renderDownsample[pass]; }

  void set_brightAlpha(const float alpha) { m_brightAlpha = alpha; }
  void set_brightOffset(const float offset) { m_brightOffset = offset; }
  void set_brightCeiling(const float ceiling) { m_brightCeiling = ceiling; }
  void set_combineStrength(const float strength) { m_combineStrength = strength; }

  float get_brightAlpha() const { return m_brightAlpha; }
  float get_brightOffset() const { return m_brightOffset; }
  float get_brightCeiling() const { return m_brightCeiling; }
  float get_combineStrength() const { return m_combineStrength; }

protected:
  std::vector<renderTarget> m_renderDownsample;
  shader                    m_shaderDownPass;
  shader                    m_shaderUpPass;
  float                     m_brightAlpha;
  float                     m_brightOffset;
  float                     m_brightCeiling;
  float                     m_combineStrength;
  const unsigned            m_Npass;
  const bool                m_isOutHDR;
};

// ============================================================================

/**
* @brief This class implements ambiant-occlusion pass.
* ...
*/
class postFX_AmbiantOcclusion
{
public:
  postFX_AmbiantOcclusion() : m_renderAOraw(renderTarget::RT_COLOR | renderTarget::RT_COLOR_SAMPLABLE), m_renderAOfinal(renderTarget::RT_COLOR | renderTarget::RT_COLOR_SAMPLABLE) {}
  ~postFX_AmbiantOcclusion() {}

  bool load(const int pwidth, const int pheigth);
  bool resize(const int pwidth, const int pheigth) { return m_renderAOraw.resize(pwidth, pheigth) && m_renderAOfinal.resize(pwidth / 2, pheigth / 2); }
  void clear();

  void process(GLuint depthTextureHandle, int depthTextureWidth, int depthTextureHeight, const glm::mat4 &matProj);
  void process(const renderTarget &depthRt, const glm::mat4 &matProj) { process(depthRt.depthHandle(), depthRt.w(), depthRt.h(), matProj); }
  void bypass();
  GLuint get_aoTextureUnit() const { return m_renderAOfinal.colorHandle(); }

  void set_radius(const float r) { m_params.x = r; }
  void set_strength(const float st) { m_params.y = st; }
  void set_power(const float pw) { m_params.z = pw; }
  void set_hboa(const bool hboa) { m_params.w = hboa ? 1.f : 0.f; } // ssao / hbao

protected:
  renderTarget m_renderAOraw;
  renderTarget m_renderAOfinal;
  shader       m_shaderAO;
  GLint        m_shaderAO_params = 0;
  shader       m_shaderBlur;
  glm::vec4    m_params = glm::vec4(10.f, 1.f, 1.f, 0.f); ///< packed parameters: (radius in world-space, strength, power, method)
  bool         m_isAOValueCleared = false;
};

// ============================================================================

/**
 * @brief This class implements a tone-mapping. A vignetting is also included.
 * Simple tone-mapping: colorMAPPED.rgb = 1.f - exp(-colorHDR.rgb * exposure)
 *                      colorOUT.rgb = pow(colorMAPPED.rgb, 1./gamma) if gamma != 1
 * Simple Vignetting:
 */
class postFX_ToneMapping
{
public:
  postFX_ToneMapping() {}
  ~postFX_ToneMapping() {}

  bool load();
  void clear();

  void resolveToneMapping(GLuint inputTextureHandle, const int outwidth, const int outheigth);
  void resolveToneMapping(GLuint inputTextureHandle, renderTarget & targetFBO);

  void set_exposure(const float exposure) { m_params.x = exposure; }
  void set_gamma(const float gamma) { m_params.y = gamma; }
  void set_saturation(const float saturation) { m_params.z = saturation; }

  float exposure() const { return m_params.x; }
  float gamma() const { return m_params.y; }
  float saturation() const { return m_params.z; }

  void set_vignetteColor(const glm::vec3 &color) { m_vignetteColor = glm::vec4(color, 1.f); }
  void set_vignettingColorIntensity(const float intensity) { m_vignettingParams.x = intensity; }
  void set_vignettingDesaturationIntensity(const float intensity) { m_vignettingParams.y = intensity; }
  void set_vignettingRoundness(const float roundness) { m_vignettingParams.z = roundness; }
  void set_vignettingSmoothness(const float smoothness) { m_vignettingParams.w = smoothness; }

protected:
  shader     m_shaderToneMap;
  GLint      m_shaderToneMap_tparams = 0;
  GLint      m_shaderToneMap_vparams = 0;
  glm::vec4  m_params = glm::vec4(1.4f, 1.f, 0.f, 0.f); ///< packed parameters: (exposure, gamma, saturation-modifier, <unsued>)
  glm::vec4  m_vignettingParams = glm::vec4(0.5f, 0.2f, 0.8f, 0.5f); ///< packed parameters: (color-intensity, desaturation-intensity, roundness, smoothness)
  glm::vec4  m_vignetteColor = glm::vec4(0.f);
};

// ============================================================================

} // namespace

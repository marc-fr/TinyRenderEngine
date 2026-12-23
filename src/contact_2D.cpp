#include "tre_contact_2D.h"

#include "tre_utils.h"

#include <math.h>

namespace tre {

// Helpers ================================================================

inline static float tri_spin(const glm::vec2 &ptA, const glm::vec2 &ptB, const glm::vec2 &ptCt)
{
    return (ptA.x - ptCt.x) * (ptB.y - ptCt.y) - (ptB.x - ptCt.x) * (ptA.y - ptCt.y);
}

// ----------------------------------------------------------------------------

/// Project the point P on line (AB) with the direction "direction".
/// It returns parametric coords (u,v) such as AQ = u * AB = AP + v * direction
inline static glm::vec2 line_project(const glm::vec2 &vAB, const glm::vec2 &vAP, const glm::vec2 &direction)
{
  const glm::vec2 nAB = { -vAB.y, vAB.x };
  const glm::vec2 nRa = { -direction.y, direction.x };

  const float det = glm::dot(vAB, nRa);
  if (fabsf(det) < 1.e-6f)
    return { -std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity() };

  glm::vec2 ret = { glm::dot(vAP, nRa), glm::dot(vAP, nAB) };
  ret *= (1.f / det);

  return ret;
}

// ----------------------------------------------------------------------------

inline static float tri_area(const glm::vec2 &ptA, const glm::vec2 &ptB, const glm::vec2 &ptCt)
{
    return 0.5f * fabsf( (ptA.x - ptCt.x) * (ptB.y - ptCt.y) - (ptB.x - ptCt.x) * (ptA.y - ptCt.y) ) ;
}

// ----------------------------------------------------------------------------

/// Compute the barycenter of the convex polygon {pts...}. Also compute the aera.
static void poly_barycenter(const std::vector<glm::vec2> &pts, glm::vec2 &center, float &aera)
{
  center = glm::vec2(0.f);
  aera = 0.f;
  for (std::size_t iQ = 2, Npts = pts.size(); iQ < Npts; ++iQ)
  {
    const float weightCurr = tri_area(pts[0], pts[iQ - 1], pts[iQ]);
    center += weightCurr * (pts[0] + pts[iQ - 1] + pts[iQ]);
    aera += weightCurr;
  }
  TRE_ASSERT(aera != 0.f);
  center *= 1.f / ( 3.f * aera);
}

// ----------------------------------------------------------------------------

/// Array on the stack. The heap is only used with large sizes.
template <class _T, std::size_t sizeLocal = 32>
struct s_localArray
{
  _T              m_local[sizeLocal];
  std::vector<_T> m_heap;
  _T              *m_ptr = m_local;
  s_localArray(std::size_t size) { if (size > sizeLocal) { m_heap.resize(size); m_ptr = m_heap.data(); } }
  s_localArray(const s_localArray &) = delete;
  _T &operator[](std::size_t i) { return m_ptr[i]; }
};

// ----------------------------------------------------------------------------

/// Circular segment, between a chord and the circle: get the area, and return the barycenter's distance from the circle's center.
static float circle_segment(const float radius, const float chordCoord, const float halfChord, float &aera)
{
  aera = radius * radius * atan2f(halfChord, chordCoord) - halfChord * chordCoord;
  return (aera > 1.e-5f * radius * radius) ? (2.f / 3.f) * halfChord * halfChord * halfChord / aera : 0.5f * (radius + chordCoord);
}

// ----------------------------------------------------------------------------

/// Returns true if an edge of the convex polygon A separates A and B.
static bool poly_separates(const std::vector<glm::vec2> &ptsA, const std::vector<glm::vec2> &ptsB)
{
  const float spinA = tri_spin(ptsA[0], ptsA[1], ptsA[2]) > 0.f ? 1.f : -1.f;
  glm::vec2 ptPrev = ptsA.back();
  for (const glm::vec2 &ptCurr : ptsA)
  {
    std::size_t iB = 0;
    while (iB < ptsB.size() && spinA * tri_spin(ptPrev, ptCurr, ptsB[iB]) < 0.f) ++iB;
    if (iB == ptsB.size()) return true;
    ptPrev = ptCurr;
  }
  return false;
}

// ----------------------------------------------------------------------------

/// Get the points of B that are inside the convex polygon A. Returns the count, or -1 if an edge of A separates the polygons.
static int poly_pointsInside(const std::vector<glm::vec2> &ptsA, const std::vector<glm::vec2> &ptsB, char *inside)
{
  const std::size_t NptsB = ptsB.size();
  const float spinA = tri_spin(ptsA[0], ptsA[1], ptsA[2]) > 0.f ? 1.f : -1.f;
  std::fill(inside, inside + NptsB, 1);
  glm::vec2 ptPrev = ptsA.back();
  for (const glm::vec2 &ptCurr : ptsA)
  {
    char any = 0;
    for (std::size_t iB = 0; iB < NptsB; ++iB)
    {
      const char in = spinA * tri_spin(ptPrev, ptCurr, ptsB[iB]) >= 0.f;
      inside[iB] &= in;
      any |= in;
    }
    if (any == 0) return -1;
    ptPrev = ptCurr;
  }
  int count = 0;
  for (std::size_t iB = 0; iB < NptsB; ++iB) count += inside[iB];
  return count;
}

// ----------------------------------------------------------------------------

/// Contact of overlapping convex polygons, when there are not exactly 2 cross-points: the normal is the shortest way out.
static bool poly_poly_general(s_contact2D &cntPolyA, const std::vector<glm::vec2> &ptsA, const std::vector<glm::vec2> &ptsB)
{
  float penet2 = std::numeric_limits<float>::max(); // squared penetration

  // compute the polygon {A && B}: cut A with each edge of B.
  s_localArray<glm::vec2> bufferPts(ptsA.size() + 2 * ptsB.size()), bufferNext(ptsA.size() + 2 * ptsB.size());
  glm::vec2 *pts = bufferPts.m_ptr, *ptsNext = bufferNext.m_ptr;
  std::size_t count = ptsA.size();
  std::copy(ptsA.begin(), ptsA.end(), pts);

  for (const bool edgesOfA : {true, false})
  {
    const std::vector<glm::vec2> &pts0 = edgesOfA ? ptsA : ptsB, &pts1 = edgesOfA ? ptsB : ptsA;
    const float spin = tri_spin(pts0[0], pts0[1], pts0[2]) > 0.f ? 1.f : -1.f;
    glm::vec2 ptPrev = pts0.back();
    for (const glm::vec2 &ptCurr : pts0)
    {
      // penetration along the normal of the edge
      const glm::vec2 inNormal = spin * glm::vec2(ptPrev.y - ptCurr.y, ptCurr.x - ptPrev.x); // (not normalized)
      const float len2 = glm::dot(inNormal, inNormal);
      float penet = 0.f;
      for (const glm::vec2 &pt : pts1) penet = glm::max(penet, glm::dot(pt - ptPrev, inNormal));
      if (penet * penet < penet2 * len2) { penet2 = penet * penet / len2; cntPolyA.normal = edgesOfA ? -inNormal : inNormal; }
      // cut
      if (!edgesOfA)
      {
        std::size_t countNext = 0;
        glm::vec2 ptLast = pts[count - 1];
        float dLast = glm::dot(ptLast - ptPrev, inNormal);
        for (std::size_t i = 0; i < count; ++i)
        {
          const glm::vec2 pt = pts[i];
          const float d = glm::dot(pt - ptPrev, inNormal);
          if ((d >= 0.f) != (dLast >= 0.f)) ptsNext[countNext++] = ptLast + (dLast / (dLast - d)) * (pt - ptLast);
          if (d >= 0.f) ptsNext[countNext++] = pt;
          ptLast = pt;
          dLast = d;
        }
        if (countNext != 0) { std::swap(pts, ptsNext); count = countNext; } // (else: numerical noise, the polygons just touch each other)
      }
      ptPrev = ptCurr;
    }
  }

  cntPolyA.penet = sqrtf(penet2);
  cntPolyA.normal = glm::normalize(cntPolyA.normal);

  float aera = 0.f;
  cntPolyA.pt = glm::vec2(0.f);
  for (std::size_t i = 2; i < count; ++i)
  {
    const float weightCurr = tri_area(pts[0], pts[i - 1], pts[i]);
    cntPolyA.pt += weightCurr * (pts[0] + pts[i - 1] + pts[i]);
    aera += 3.f * weightCurr;
  }
  cntPolyA.pt = aera > 0.f ? cntPolyA.pt / aera : pts[0];
  return true;
}

// (0D in 2D) Simple penetration test of a point of a polygon ==========================

bool s_contact2D::point_ydown(s_contact2D &cntDown,
                              const glm::vec2 &point,
                              const float ylim)
{
  if (point.y > ylim)
    return false;
  // we have contact
  cntDown.pt = { point.x, ylim };
  cntDown.normal = { 0.f, 1.f };
  cntDown.penet = ylim - point.y;
  return true;
}

// ----------------------------------------------------------------------------

bool s_contact2D::point_tri(const glm::vec2 &point,
                            const glm::vec2 &pt0, const glm::vec2 &pt1, const glm::vec2 &pt2)
{
  const bool b1 = tri_spin(pt0, pt1, point) < 0.f;
  const bool b2 = tri_spin(pt1, pt2, point) < 0.f;
  const bool b3 = tri_spin(pt2, pt0, point) < 0.f;
  return ((b1 == b2) && (b2 == b3));
}

// ----------------------------------------------------------------------------

bool s_contact2D::point_tri(s_contact2D &cntTri,
                            const glm::vec2 &point,
                            const glm::vec2 &pt0, const glm::vec2 &pt1, const glm::vec2 &pt2)
{
  const float distsqareP0 = (point.x-pt0.x)*(point.x-pt0.x) + (point.y-pt0.y)*(point.y-pt0.y);
  const float distsqareP1 = (point.x-pt1.x)*(point.x-pt1.x) + (point.y-pt1.y)*(point.y-pt1.y);
  const float distsqareP2 = (point.x-pt2.x)*(point.x-pt2.x) + (point.y-pt2.y)*(point.y-pt2.y);
  if (distsqareP0 < 1.e-6f)
  {
    cntTri.pt = pt0;
    cntTri.penet = 0.f;
    cntTri.normal = glm::normalize(pt0*0.667f - pt1*0.333f - pt2*0.333f);
    return true;
  }
  if (distsqareP1 < 1.e-6f)
  {
    cntTri.pt = pt1;
    cntTri.penet = 0.f;
    cntTri.normal = glm::normalize(pt1*0.667f - pt0*0.333f - pt2*0.333f);
    return true;
  }
  if (distsqareP2 < 1.e-6f)
  {
    cntTri.pt = pt2;
    cntTri.penet = 0.f;
    cntTri.normal = glm::normalize(pt2*0.667f - pt1*0.333f - pt0*0.333f);
    return true;
  }
  float projP01 = tri_spin(pt0, pt1, point) / sqrtf((pt1.x-pt0.x)*(pt1.x-pt0.x) + (pt1.y-pt0.y)*(pt1.y-pt0.y));
  float projP12 = tri_spin(pt1, pt2, point) / sqrtf((pt2.x-pt1.x)*(pt2.x-pt1.x) + (pt2.y-pt1.y)*(pt2.y-pt1.y));
  float projP02 = tri_spin(pt2, pt0, point) / sqrtf((pt2.x-pt0.x)*(pt2.x-pt0.x) + (pt2.y-pt0.y)*(pt2.y-pt0.y));
  const bool b1 = projP01 < 0.f;
  const bool b2 = projP02 < 0.f;
  const bool b3 = projP12 < 0.f;
  projP01 = fabsf(projP01);
  projP02 = fabsf(projP02);
  projP12 = fabsf(projP12);

  if ((b1 == b2) && (b2 == b3))
  {
    if ( projP01<projP02 && projP01<projP12 )
    {
      cntTri.normal = glm::normalize(pt1-pt0);
      const float swap = - cntTri.normal.x;
      cntTri.normal.x = cntTri.normal.y;
      cntTri.normal.y = swap;
      if (b1) cntTri.normal = - cntTri.normal;
      cntTri.penet = projP01;
      cntTri.pt = point + cntTri.penet * cntTri.normal;
    }
    else if ( projP02<projP01 && projP02<projP12 )
    {
      cntTri.normal = glm::normalize(pt0-pt2);
      const float swap = - cntTri.normal.x;
      cntTri.normal.x = cntTri.normal.y;
      cntTri.normal.y = swap;
      if (b1) cntTri.normal = - cntTri.normal;
      cntTri.penet = projP02;
      cntTri.pt = point + cntTri.penet * cntTri.normal;
    }
    else
    {
      cntTri.normal = glm::normalize(pt2-pt1);
      const float swap = - cntTri.normal.x;
      cntTri.normal.x = cntTri.normal.y;
      cntTri.normal.y = swap;
      if (b1) cntTri.normal = - cntTri.normal;
      cntTri.penet = projP12;
      cntTri.pt = point + cntTri.penet * cntTri.normal;
    }
    return true;
  }
  //else
  return false;
}

// ----------------------------------------------------------------------------

bool s_contact2D::point_box(const glm::vec2 &point,
                            const glm::vec4 & AABB)
{
  const bool inX = AABB.x <= point.x && point.x <= AABB.z;
  const bool inY = AABB.y <= point.y && point.y <= AABB.w;
  if (!inX || !inY) return false;
  return true;
}

// ----------------------------------------------------------------------------

bool s_contact2D::point_box(s_contact2D &cntBox,
                            const glm::vec2 &point,
                            const glm::vec4 & AABB)
{
  const glm::vec2 ptA(AABB.x, AABB.y);
  const glm::vec2 ptB(AABB.z, AABB.w);

  const bool inX = ptA.x < point.x && point.x < ptB.x;
  const bool inY = ptA.y < point.y && point.y < ptB.y;
  if (!inX || !inY) return false;
  cntBox.penet = (ptB.x - ptA.x) + (ptB.y - ptA.y); // any max value
  {
    const float dist = point.x - ptA.x;
    if (dist < cntBox.penet)
    {
      cntBox.penet = dist;
      cntBox.normal = {-1.f, 0.f};
      cntBox.pt = {ptA.x, point.y};
    }
  }
  {
    const float dist = ptB.x - point.x;
    if (dist < cntBox.penet)
    {
      cntBox.penet = dist;
      cntBox.normal = {1.f, 0.f};
      cntBox.pt = {ptB.x, point.y};
    }
  }
  {
    const float dist = point.y - ptA.y;
    if (dist < cntBox.penet)
    {
      cntBox.penet = dist;
      cntBox.normal = {0.f, -1.f};
      cntBox.pt = {point.x, ptA.y};
    }
  }
  {
    const float dist = ptB.y - point.y;
    if (dist < cntBox.penet)
    {
      cntBox.penet = dist;
      cntBox.normal = {0.f, 1.f};
      cntBox.pt = {point.x, ptB.y};
    }
  }
  return true;
}

// ----------------------------------------------------------------------------

bool s_contact2D::point_poly(const glm::vec2 &point,
                             const std::vector<glm::vec2> &pts)
{
  if (pts.size() < 3)
    return false;

  const bool polySpin = tri_spin(pts[0],pts[1],pts[2]) > 0.f;
  const float SignSpin = polySpin ? 1.f : -1.f;

  glm::vec2 ptPrev = pts.back();
  for (const glm::vec2 &ptCurr : pts)
  {
    if (tri_spin(ptPrev, ptCurr, point) * SignSpin < 0.f)
      return false;
    ptPrev = ptCurr;
  }

  return true;
}

// ----------------------------------------------------------------------------

bool s_contact2D::point_poly(s_contact2D &cntPoly,
                             const glm::vec2 &point,
                             const std::vector<glm::vec2> &pts)
{
  if (pts.size() < 3)
    return false;

  const bool polySpin = tri_spin(pts[0],pts[1],pts[2]) > 0.f;
  const float SignSpin = polySpin ? 1.f : -1.f;

  cntPoly.penet = std::numeric_limits<float>::infinity();

  glm::vec2 ptPrev = pts.back();
  for (const glm::vec2 &ptCurr : pts)
  {
    const glm::vec2 edge = ptCurr - ptPrev;
    const glm::vec2 eN = SignSpin * glm::vec2(-edge.y, edge.x);
    const float d = glm::dot(point - ptPrev, eN);
    if (d < 0.f) return false;
    const float eNlen = glm::length(eN);
    const float dR = d / eNlen;
    if (cntPoly.penet > dR)
    {
      cntPoly.penet = dR;
      cntPoly.normal = -eN / eNlen;
    }
    ptPrev = ptCurr;
  }
  cntPoly.pt = point + cntPoly.penet * cntPoly.normal;
  return true;
}

// ----------------------------------------------------------------------------

bool s_contact2D::point_circle(const glm::vec2 &point,
                               const glm::vec2 center, const float radius)
{
  const glm::vec2 CP = point - center;
  const float CPn2 = glm::dot(CP, CP);
  const float r2 = radius * radius;
  return (CPn2 <= r2);
}

// ----------------------------------------------------------------------------

bool s_contact2D::point_circle(s_contact2D &cntCircle,
                               const glm::vec2 &point,
                               const glm::vec2 center, const float radius)
{
  const glm::vec2 CP = point - center;
  const float CPn2 = glm::dot(CP, CP);
  const float r2 = radius * radius;
  if (CPn2 > r2)
    return false;
  if (CPn2 < 1.e-12f)
  {
    cntCircle.normal = {1.f, 0.f};
    cntCircle.penet = radius;
    cntCircle.pt = center + radius * cntCircle.normal;
    return true;
  }
  const float CPn = sqrtf(CPn2);
  const float invCPn = 1.f / CPn;
  cntCircle.pt = center + CP * (radius * invCPn);
  cntCircle.normal = CP * invCPn;
  cntCircle.penet = radius - CPn;
  return true;
}

// (1D <-> 1D) Edge cross ===============================================================

bool s_contact2D::cross_line_line(glm::vec2 &crossPt,
                                  const glm::vec2 &pt0, const glm::vec2 &pt1,
                                  const glm::vec2 &ptA, const glm::vec2 &ptB)
{
  const glm::vec2 vAB = ptB - ptA;
  const glm::vec2 v01 = pt1 - pt0;
  const glm::vec2 v0A = ptA - pt0;

  const glm::vec2 cUV = line_project(v01, v0A, vAB);
  const float     coordu = cUV.x;
  const float     coordv = cUV.y;

  if (coordu < 0.f || coordu > 1.f)
    return false;

  if (coordv < 0.f || coordv > 1.f)
    return false;

  crossPt = pt0 + coordu * v01;
  return true;
}

// ----------------------------------------------------------------------------

bool s_contact2D::cross_yline_line(glm::vec2 &crossPt,
                                   const float y0,
                                   const glm::vec2 &ptA, const glm::vec2 &ptB)
{
  if (ptA.y > y0 && ptB.y > y0) return false;
  if (ptA.y < y0 && ptB.y < y0) return false;

  const glm::vec2 vAB = ptB - ptA;
  const glm::vec2 vA0 = glm::vec2(0.f, y0 - ptA.y);
  const float a = std::abs(vAB.y) < 1.e-6f ? 0.5f : vA0.y / vAB.y;
  crossPt = glm::vec2(ptA.x + vAB.x * a, y0);
  return true;
}

// ----------------------------------------------------------------------------

/// Returns the count of cross-points
static std::size_t line_circle(glm::vec2 crossPts[2], const glm::vec2 &pt0, const glm::vec2 &pt1, const glm::vec2 &center, const float radius)
{
  const glm::vec2 v01 = pt1 - pt0;
  const glm::vec2 v0C = center - pt0;

  const glm::vec2 n01 = glm::normalize(glm::vec2(-v01.y, v01.x));

  const glm::vec2 coordUV = line_project(v01, v0C, n01); // can be inlined and simplified !

  const float delta = coordUV.y * coordUV.y - radius * radius;
  if (delta > 0.f)
    return 0;

  if (delta > -1.e-6f * radius * radius)
  {
    // single cross pt
    if (0 <= coordUV.x && coordUV.x <= 1.f)
    {
      crossPts[0] = pt0 + coordUV.x * v01;
      return 1;
    }
    return 0;
  }

  std::size_t count = 0;
  const float cd = sqrtf(-delta / glm::dot(v01,v01));

  const float u0 = coordUV.x - cd;
  const bool  valid0 = 0.f <= u0 && u0 <= 1.f;
  if (valid0)
    crossPts[count++] = pt0 + u0 * v01;

  const float u1 = coordUV.x + cd;
  const bool  valid1 = 0.f <= u1 && u1 <= 1.f;
  if (valid1)
    crossPts[count++] = pt0 + u1 * v01;

  return count;
}

// ----------------------------------------------------------------------------

bool s_contact2D::cross_line_circle(std::vector<glm::vec2> &crossPts,
                                    const glm::vec2 &pt0, const glm::vec2 &pt1,
                                    const glm::vec2 &center, const float radius)
{
  crossPts.resize(2);
  crossPts.resize(line_circle(crossPts.data(), pt0, pt1, center, radius));
  return !crossPts.empty();
}

// (2D in 2D) ===============================================================

bool s_contact2D::ydown_poly(const float limy,
                             const std::vector<glm::vec2> &pts)
{
  if (pts.size() < 3)
    return false;

  for (const glm::vec2 &pt : pts)
  {
    if (pt.y <= limy) return true;
  }

  return false;
}

// ----------------------------------------------------------------------------

bool s_contact2D::ydown_poly(s_contact2D &cntDown,
                             const float limy,
                             const std::vector<glm::vec2> &pts)
{
  const std::size_t Npts = pts.size();
  if (Npts < 3)
    return false;

  cntDown.normal = { 0.f, 1.f };

  // find first inside pt
  std::size_t iP = 0;
  while (pts[iP].y <= limy && ++iP < Npts) {}
  if (iP == Npts)
  {
    // all points are inside.
    float dummy;
    poly_barycenter(pts, cntDown.pt, dummy);
    cntDown.penet = limy - pts[0].y;
    for (std::size_t iQ = 1; iQ < Npts; ++iQ)
    {
      // penetration
      const float penetCurr = limy - pts[iQ].y;
      if (penetCurr > cntDown.penet) cntDown.penet = penetCurr;
    }
    return true;
  }
  while (pts[iP].y > limy && ++iP < Npts) {}
  if (iP == Npts)
  {
    if (pts[0].y <= limy)
      iP = 0;
    else
      return false; // all points are outside.
  }

  cntDown.penet = limy - pts[iP].y;

  const glm::vec2 *ptBefore = (iP == 0) ? &pts[Npts - 1] : &pts[iP - 1];

  glm::vec2 ptBegin;
  cross_yline_line(ptBegin, limy, *ptBefore, pts[iP]);

  // advance
  ptBefore = &pts[iP];
  iP = (iP == Npts - 1) ? 0 : iP + 1;

  glm::vec2 cntCenter = glm::vec2(0.f);
  float weightTotal = 0.f;

  while (pts[iP].y <= limy)
  {
    const glm::vec2 &ptCurr = pts[iP];
    // penetration
    const float penetCurr = limy - pts[iP].y;
    if (penetCurr > cntDown.penet) cntDown.penet = penetCurr;
    // triangle (ptBegin, ptBefore, ptCurr)
    const float weightCurr = tri_area(ptBegin, *ptBefore, ptCurr);
    cntCenter += weightCurr * (ptBegin + *ptBefore + ptCurr);
    weightTotal += 3.f * weightCurr;
    // advance
    ptBefore = &ptCurr;
    iP = (iP == Npts - 1) ? 0 : iP + 1;
  }

  glm::vec2 ptEnd;
  cross_yline_line(ptEnd, limy, *ptBefore, pts[iP]);

  {
    // triangle (ptBegin, ptBefore, ptEnd)
    const float weightCurr = tri_area(ptBegin, *ptBefore, ptEnd);
    cntCenter += weightCurr * (ptBegin + *ptBefore + ptEnd);
    weightTotal += 3.f * weightCurr;
  }

  cntDown.pt = weightTotal < 1.e-8f ? ptBegin : cntCenter * (1.f / weightTotal);

  return true;
}

// ----------------------------------------------------------------------------

bool s_contact2D::ydown_circle(const float limy, const glm::vec2 &center, const float radius)
{
  return (center.y - radius <= limy);
}

// ----------------------------------------------------------------------------

bool s_contact2D::ydown_circle(s_contact2D &cntDown,
                             const float limy,
                             const glm::vec2 &center, const float radius)
{
  if (center.y - radius > limy) return false; // early return

  const float cntPtY = (center.y + radius < limy) ? center.y : 0.5f * limy + (center.y - radius) * 0.5f; // approxim.

  cntDown.pt = { center.x, cntPtY };
  cntDown.normal = { 0.f, 1.f };
  cntDown.penet = limy - center.y + radius;

  return true;
}

// ----------------------------------------------------------------------------

bool s_contact2D::box_box(const glm::vec4 &AABB_0, const glm::vec4 &AABB_1)
{
  if ( AABB_0.x > AABB_1.z ) return false;
  if ( AABB_0.z < AABB_1.x ) return false;
  if ( AABB_0.y > AABB_1.w ) return false;
  if ( AABB_0.w < AABB_1.y ) return false;
  return true;
}

// ----------------------------------------------------------------------------

bool s_contact2D::box_poly(const glm::vec4 &AABB,
                           const std::vector<glm::vec2> &pts)
{
  if (pts.size() < 3)
    return false;

  // using "shadow" technique

  // edges of box
  glm::vec2 bmin = pts[0], bmax = pts[0];
  for (const glm::vec2 &pt : pts)
  {
    bmin = glm::min(bmin, pt);
    bmax = glm::max(bmax, pt);
  }
  if (bmax.x < AABB.x) return false;
  if (bmax.y < AABB.y) return false;
  if (bmin.x > AABB.z) return false;
  if (bmin.y > AABB.w) return false;

  // edges of poly
  const bool polySpin = tri_spin(pts[0],pts[1],pts[2]) > 0.f;
  const float SignSpin = polySpin ? 1.f : -1.f;
  glm::vec2 ptPrev = pts.back();
  for (const glm::vec2 &pt : pts)
  {
    const glm::vec2 e = pt - ptPrev;
    const glm::vec2 n = SignSpin * glm::vec2(-e.y, e.x);
    if (glm::dot(glm::vec2(AABB.x, AABB.y) - ptPrev, n) < 0.f &&
        glm::dot(glm::vec2(AABB.x, AABB.w) - ptPrev, n) < 0.f &&
        glm::dot(glm::vec2(AABB.z, AABB.y) - ptPrev, n) < 0.f &&
        glm::dot(glm::vec2(AABB.z, AABB.w) - ptPrev, n) < 0.f) return false;
    ptPrev = pt;
  }

  return true;
}

// ----------------------------------------------------------------------------

bool s_contact2D::box_poly(s_contact2D &cntBox,
                           const glm::vec4 &AABB,
                           const std::vector<glm::vec2> &pts)
{
  std::vector<glm::vec2> boxPoly(4);
  boxPoly[0] = glm::vec2(AABB.x, AABB.y);
  boxPoly[1] = glm::vec2(AABB.x, AABB.w);
  boxPoly[2] = glm::vec2(AABB.z, AABB.w);
  boxPoly[3] = glm::vec2(AABB.z, AABB.y);

  return poly_poly(cntBox, boxPoly, pts);
}

// ----------------------------------------------------------------------------

bool s_contact2D::box_circle(const glm::vec4 &AABB, const glm::vec2 &center, const float radius)
{
  const glm::vec2 ptA(AABB.x, AABB.y);
  const glm::vec2 ptB(AABB.z, AABB.w);

  const bool inX_large = ptA.x - radius < center.x && center.x < ptB.x + radius;
  const bool inY_large = ptA.y - radius < center.y && center.y < ptB.y + radius;
  if (!inX_large || !inY_large) return false;

  const bool inX_exact = ptA.x < center.x && center.x < ptB.x;
  const bool inY_exact = ptA.y < center.y && center.y < ptB.y;

  if (!inX_exact && !inY_exact)
  {
    float penet = 0.f;
    const glm::vec2 p[4] = { ptA, ptB, {ptA.x, ptB.y}, {ptB.x, ptA.y} };
    for (std::size_t i = 0; i < 4; ++i)
    {
      const glm::vec2 v = center - p[i];
      const float dist = glm::length(v);
      if (radius - dist > penet) // closest corner
      {
        penet = radius - dist;
      }
    }
    if (penet == 0.f)
      return false;
  }

  return true;
}

// ----------------------------------------------------------------------------

bool s_contact2D::box_circle(s_contact2D &cntBox,
                             const glm::vec4 &AABB,
                             const glm::vec2 &center, const float radius)
{
  const glm::vec2 ptA(AABB.x, AABB.y);
  const glm::vec2 ptB(AABB.z, AABB.w);

  const bool inX_large = ptA.x - radius < center.x && center.x < ptB.x + radius;
  const bool inY_large = ptA.y - radius < center.y && center.y < ptB.y + radius;
  if (!inX_large || !inY_large) return false;

  const bool inX_exact = ptA.x < center.x && center.x < ptB.x;
  const bool inY_exact = ptA.y < center.y && center.y < ptB.y;

  if (inY_exact)
  {
    const float dist0 = center.x - ptA.x + radius;
    const float dist1 = ptB.x - center.x + radius;

    if (dist0 < dist1)
    {
      cntBox.penet = dist0;
      cntBox.normal = {-1.f, 0.f};
      if (dist0 > 2.f * radius) cntBox.pt = center;
      else                      cntBox.pt = {0.5f * (center.x + radius) + 0.5f * ptA.x, center.y};
    }
    else
    {
      cntBox.penet = dist1;
      cntBox.normal = {1.f, 0.f};
      if (dist1 > 2.f * radius) cntBox.pt = center;
      else                      cntBox.pt = {0.5f * (center.x - radius) + 0.5f * ptB.x, center.y};
    }
  }
  if (inX_exact && (!inY_exact || radius + glm::min(center.y - ptA.y, ptB.y - center.y) < cntBox.penet)) // shortest way out
  {
    const float dist0 = center.y - ptA.y + radius;
    const float dist1 = ptB.y - center.y + radius;

    if (dist0 < dist1)
    {
      cntBox.penet = dist0;
      cntBox.normal = {0.f, -1.f};
      if (dist0 > 2.f * radius) cntBox.pt = center;
      else                      cntBox.pt = {center.x, 0.5f * (center.y + radius) + 0.5f * ptA.y};
    }
    else
    {
      cntBox.penet = dist1;
      cntBox.normal = {0.f, 1.f};
      if (dist1 > 2.f * radius) cntBox.pt = center;
      else                      cntBox.pt = {center.x, 0.5f * (center.y - radius) + 0.5f * ptB.y};
    }
  }
  if (!inX_exact && !inY_exact)
  {
    cntBox.penet = 0.f;
    const glm::vec2 p[4] = { ptA, ptB, {ptA.x, ptB.y}, {ptB.x, ptA.y} };
    for (std::size_t i = 0; i < 4; ++i)
    {
      const glm::vec2 v = center - p[i];
      const float dist = glm::length(v);
      if (radius - dist > cntBox.penet) // closest corner
      {
        cntBox.penet = radius - dist;
        cntBox.normal = v / dist;
      }
    }
    if (cntBox.penet == 0.f)
      return false;
    cntBox.pt = center - (radius - 0.5f * cntBox.penet) * cntBox.normal;
  }

  return true;
}

// ----------------------------------------------------------------------------

bool s_contact2D::circle_poly(const glm::vec2 &center, const float radius,
                              const std::vector<glm::vec2> &pts)
{
  if (pts.size() < 3)
    return false;

  if (point_poly(center, pts))
      return true;

  glm::vec2 ptPrev = pts.back();
  for (const glm::vec2 &ptCurr : pts)
  {
    const glm::vec2 edge = ptCurr - ptPrev, vPC = center - ptPrev;
    const glm::vec2 vEC = vPC - glm::clamp(glm::dot(vPC, edge) / glm::dot(edge, edge), 0.f, 1.f) * edge; // from the closest point of the edge
    if (glm::dot(vEC, vEC) <= radius * radius)
      return true;
    ptPrev = ptCurr;
  }

  return false;
}

// ----------------------------------------------------------------------------

bool s_contact2D::circle_poly(s_contact2D &cntCircle,
                              const glm::vec2 &center, const float radius,
                              const std::vector<glm::vec2> &pts)
{
  const std::size_t Npts = pts.size();
  if (Npts < 3)
    return false;

  const float polySpin = tri_spin(pts[0],pts[1],pts[2]) > 0.f ? 1.f : -1.f;

  // pre-compute points inside the circle
  s_localArray<char> ptsInside(Npts);
  for (std::size_t i = 0; i < Npts; ++i)
    ptsInside[i] = point_circle(pts[i], center, radius); // can be inlined and improved.

  // get the first point inside
  std::size_t ptInside = 0;
  if (ptsInside[Npts - 1] != 0)
  {
    ptInside = Npts;
    while (ptInside-- != 0 && ptsInside[ptInside] != 0) {}
    ++ptInside;
  }
  else
  {
    while (ptInside < Npts && ptsInside[ptInside] == 0) { ++ptInside; }
  }

  // no pt inside -> check all the poly's edge
  if (ptInside == Npts)
  {
    cntCircle.penet = std::numeric_limits<float>::infinity();
    glm::vec2 crossPts[2];
    glm::vec2 ptPrev = pts.back();
    for (const glm::vec2 &ptCurr : pts)
    {
      if (const std::size_t count = line_circle(crossPts, ptPrev, ptCurr, center, radius))
      {
        const glm::vec2 midPt = 0.5f * (crossPts[0] + crossPts[count - 1]);
        const glm::vec2 vPrevCurr = ptCurr - ptPrev;
        const glm::vec2 inNormal = glm::normalize(glm::vec2(-vPrevCurr.y, vPrevCurr.x)) * polySpin;
        const glm::vec2 vCP = midPt - center;
        const float distCP = glm::dot(inNormal, vCP);
        if (radius - distCP < cntCircle.penet) // keep the edge with the shortest way out
        {
          float dummy;
          cntCircle.normal = inNormal;
          cntCircle.penet = radius - distCP;
          cntCircle.pt = center + circle_segment(radius, distCP, glm::length(midPt - crossPts[0]), dummy) * inNormal;
        }
      }
      ptPrev = ptCurr;
    }
    if (std::isfinite(cntCircle.penet)) return true;
    // no crossing -> the circle is included in the poly, or it is outside
    if (!point_poly(cntCircle, center, pts)) return false;
    cntCircle.normal = -cntCircle.normal;
    cntCircle.penet += radius;
    cntCircle.pt = center;
    return true;
  }

  // get the first point outside
  std::size_t ptOutside = ptsInside[Npts - 1] != 0 ? 0 : ptInside;
  while (ptOutside < Npts && ptsInside[ptOutside] != 0) { ++ptOutside;  }

  // no pt outside -> the poly is included in the circle
  if (ptOutside == Npts)
  {
    float dummy;
    poly_barycenter(pts, cntCircle.pt, dummy);
    const glm::vec2 vCP = cntCircle.pt - center;
    cntCircle.normal = glm::dot(vCP, vCP) > 1.e-12f * radius * radius ? glm::normalize(vCP) : glm::vec2(1.f, 0.f);
    cntCircle.penet = 0.f;
    for (const glm::vec2 &pt : pts) cntCircle.penet = glm::max(cntCircle.penet, radius - glm::dot(pt - center, cntCircle.normal));
    return true;
  }

  // compute the 2 cross-points
  const std::size_t ptOutsideLast = ptInside == 0 ? Npts - 1 : ptInside - 1;
  const std::size_t ptInsideFirst = ptInside;
  const std::size_t ptInsideLast = ptOutside == 0 ? Npts - 1 : ptOutside - 1;
  const std::size_t ptOutsideFirst = ptOutside;

  glm::vec2 ptsCross[2];
  if (line_circle(ptsCross, pts[ptOutsideLast], pts[ptInsideFirst], center, radius) == 0)
    ptsCross[0] = pts[ptInsideFirst]; // (numerical noise)
  const glm::vec2 ptCrossBegin = ptsCross[0];

  if (line_circle(ptsCross, pts[ptInsideLast], pts[ptOutsideFirst], center, radius) == 0)
    ptsCross[0] = pts[ptInsideLast];
  const glm::vec2 ptCrossEnd = ptsCross[0];

  const glm::vec2 vCrossBeginEnd = ptCrossEnd - ptCrossBegin;
  const float vCrossSign = polySpin * tri_spin(ptCrossBegin, ptCrossEnd, center) >= 0.f ? 1.f : -1.f;
  const float circleCurvatureDepth = radius + vCrossSign * sqrtf(radius * radius - 0.25f * glm::dot(vCrossBeginEnd, vCrossBeginEnd));

  // compute the normal
  if (glm::dot(vCrossBeginEnd, vCrossBeginEnd) > 1.e-12f)
  {
    cntCircle.normal = polySpin * glm::normalize(glm::vec2(-vCrossBeginEnd.y, vCrossBeginEnd.x));
  }
  else
  {
    cntCircle.normal = glm::normalize(ptCrossBegin - center);
  }

  // compute the barycenter
  {
    glm::vec2 ptSum(0.f);
    float aera = 0.f;
    glm::vec2 ptPrev = pts[ptInsideFirst];
    const auto addPoint = [&](const glm::vec2 &pt)
      {
        const float weightCurr = tri_area(ptCrossBegin, ptPrev, pt);
        ptSum += weightCurr * (ptCrossBegin + ptPrev + pt);
        aera += weightCurr;
        ptPrev = pt;
      };
    for (std::size_t iP = ptInsideFirst; iP != ptOutsideFirst; iP = (iP == Npts - 1) ? 0 : iP + 1) addPoint(pts[iP]);
    addPoint(ptCrossEnd);
    ptSum /= 3.f;
    float aeraCircleCurve;
    const float coordCircleCurve = circle_segment(radius, radius - circleCurvatureDepth, 0.5f * glm::length(vCrossBeginEnd), aeraCircleCurve);
    ptSum += aeraCircleCurve * (center + coordCircleCurve * cntCircle.normal);
    aera  += aeraCircleCurve;

    cntCircle.pt = aera < 1.e-8f ? ptCrossBegin : ptSum / aera;
  }

  // compute the penetration
  {
    float maxCoord = glm::dot(ptCrossBegin, cntCircle.normal); // == glm::dot(ptCrossEnd, cntCircle.normal)
    float minCoord = maxCoord;

    for (std::size_t iP = 0; iP < Npts; ++iP)
    {
      if (ptsInside[iP] == 0) continue;
      const float coord = glm::dot(pts[iP], cntCircle.normal);
      if (coord > maxCoord) maxCoord = coord;
      if (coord < minCoord) minCoord = coord;
    }

    cntCircle.penet = maxCoord - minCoord + circleCurvatureDepth;
  }

  return true;
}

// ----------------------------------------------------------------------------

bool s_contact2D::circle_circle(s_contact2D &cntCircleA,
                                const glm::vec2 &centerA, const float radiusA,
                                const glm::vec2 &centerB, const float radiusB)
{
  const float radiusApB = radiusA + radiusB;
  const float radiusApBsquared = radiusApB * radiusApB;

  const glm::vec2 vBA = centerA - centerB;
  const float distSquared = glm::dot(vBA, vBA);
  if (distSquared > radiusApBsquared)
    return false;

  cntCircleA.pt = (centerA / radiusA + centerB / radiusB) / (1.f/radiusA + 1.f/radiusB);
  cntCircleA.penet = sqrtf(distSquared) - radiusApB;
  cntCircleA.normal = glm::normalize(vBA);

  return true;
}

// ----------------------------------------------------------------------------

bool s_contact2D::poly_poly(const std::vector<glm::vec2> &ptsA,
                            const std::vector<glm::vec2> &ptsB)
{
  const std::size_t NptsA = ptsA.size();
  const std::size_t NptsB = ptsB.size();

  if (NptsA < 3 || NptsB < 3)
    return false;

  return !poly_separates(ptsA, ptsB) && !poly_separates(ptsB, ptsA);
}

// ----------------------------------------------------------------------------

bool s_contact2D::poly_poly(s_contact2D &cntPolyA,
                            const std::vector<glm::vec2> &ptsA,
                            const std::vector<glm::vec2> &ptsB)
{
  const std::size_t NptsA = ptsA.size();
  const std::size_t NptsB = ptsB.size();

  if (NptsA < 3 || NptsB < 3)
    return false;

  // pre-compute points inside the geometry.
  s_localArray<char> ptsBInside(NptsB);
  s_localArray<char> ptsAInside(NptsA);
  const int countB = poly_pointsInside(ptsA, ptsB, ptsBInside.m_ptr);
  if (countB < 0) return false; // separated
  const int countA = poly_pointsInside(ptsB, ptsA, ptsAInside.m_ptr);
  if (countA < 0) return false; // separated
  const std::size_t countInside = std::size_t(countA + countB);
  if (countInside == 0) // the polygons cross each other
    return poly_poly_general(cntPolyA, ptsA, ptsB);

  // get points range for the polyB iP{being, end}
  std::size_t iBbegin = 0;
  if (ptsBInside[NptsB - 1] != 0 || ptsBInside[0] == 0)
  {
    while (iBbegin < NptsB && ptsBInside[iBbegin] != 0) { ++iBbegin; }
  }
  if (iBbegin == NptsB)
  {
    // the polyB is included in the polyA
    float dummy;
    glm::vec2 localCenter;
    poly_barycenter(ptsB, localCenter, dummy);
    if (!point_poly(cntPolyA, localCenter, ptsA)) return poly_poly_general(cntPolyA, ptsA, ptsB);
    const glm::vec2 ptEdge = cntPolyA.pt;
    for (const glm::vec2 &pt : ptsB) cntPolyA.penet = glm::max(cntPolyA.penet, glm::dot(ptEdge - pt, cntPolyA.normal)); // whole polygon
    cntPolyA.pt = localCenter;
    return true;
  }
  while (ptsBInside[iBbegin] == 0 && ++iBbegin < NptsB) {}

  std::size_t iBend = ptsBInside[NptsB - 1] != 0 ? 0 : iBbegin;
  while (iBend < NptsB && ptsBInside[iBend] != 0) { ++iBend;  }

  // get points range for the polyA iB{begin, end}
  std::size_t iAbegin = 0;
  if (ptsAInside[NptsA - 1] != 0 || ptsAInside[0] == 0)
  {
    while (iAbegin < NptsA && ptsAInside[iAbegin] != 0) { ++iAbegin; }
  }
  if (iAbegin == NptsA)
  {
    // the polyA is included in the polyB
    float dummy;
    glm::vec2 localCenter;
    poly_barycenter(ptsA, localCenter, dummy);
    if (!point_poly(cntPolyA, localCenter, ptsB)) return poly_poly_general(cntPolyA, ptsA, ptsB);
    const glm::vec2 ptEdge = cntPolyA.pt;
    for (const glm::vec2 &pt : ptsA) cntPolyA.penet = glm::max(cntPolyA.penet, glm::dot(ptEdge - pt, cntPolyA.normal)); // whole polygon
    cntPolyA.normal = -cntPolyA.normal;
    cntPolyA.pt = localCenter;
    return true;
  }
  while (iAbegin < NptsA && ptsAInside[iAbegin] == 0) { ++iAbegin; }

  std::size_t iAend = ptsAInside[NptsA - 1] != 0 ? 0 : iAbegin;
  while (iAend < NptsA && ptsAInside[iAend] != 0) { ++iAend; }

  // check validity: the inside points must be consecutive
  const std::size_t countInsideB = (iBbegin == NptsB) ? 0 : (iBend + NptsB - iBbegin) % NptsB;
  const std::size_t countInsideA = (iAbegin == NptsA) ? 0 : (iAend + NptsA - iAbegin) % NptsA;
  if (countInsideA + countInsideB != countInside)
    return poly_poly_general(cntPolyA, ptsA, ptsB);

  // compute the 2 cross-points
  // (and compute the normal)

  const std::size_t iBbeginM1 = iBbegin == 0 ? NptsB - 1 : iBbegin - 1;
  const std::size_t iBendM1 = iBend == 0 ? NptsB - 1 : iBend - 1;

  const std::size_t iAbeginM1 = iAbegin == 0 ? NptsA - 1 : iAbegin - 1;
  const std::size_t iAendM1 = iAend == 0 ? NptsA - 1 : iAend - 1;

  glm::vec2 ptCrossBegin;
  glm::vec2 ptCrossEnd;

  if (iBbegin == NptsB)
  {
    glm::vec2 ptPrev = ptsB.back();
    std::size_t iB;
    for (iB = 0; iB < NptsB; ++iB)
    {
      if (cross_line_line(ptCrossEnd, ptsA[iAbeginM1], ptsA[iAbegin], ptPrev, ptsB[iB]))
        break;
      ptPrev = ptsB[iB];
    }
    const bool crossSameLine = iB != NptsB && cross_line_line(ptCrossBegin, ptsA[iAendM1], ptsA[iAend], ptPrev, ptsB[iB]);
    if (!crossSameLine)
      return poly_poly_general(cntPolyA, ptsA, ptsB);

    const glm::vec2 vecSide = ptsB[iB] - ptPrev;
    const float polySpinB = (tri_spin(ptsB[0],ptsB[1],ptsB[2]) > 0.f) ? 1.f : -1.f;
    cntPolyA.normal = polySpinB * glm::normalize(glm::vec2(-vecSide.y, vecSide.x));

  }
  else if (iAbegin == NptsA)
  {
    glm::vec2 ptPrev = ptsA.back();
    std::size_t iA;
    for (iA = 0; iA < NptsA; ++iA)
    {
      if (cross_line_line(ptCrossBegin, ptsB[iBbeginM1], ptsB[iBbegin], ptPrev, ptsA[iA]))
        break;
      ptPrev = ptsA[iA];
    }
    const bool crossSameLine = iA != NptsA && cross_line_line(ptCrossEnd, ptsB[iBendM1], ptsB[iBend], ptPrev, ptsA[iA]);
    if (!crossSameLine)
      return poly_poly_general(cntPolyA, ptsA, ptsB);

    const glm::vec2 vecSide = ptsA[iA] - ptPrev;
    const float polySpinA = (tri_spin(ptsA[0],ptsA[1],ptsA[2]) > 0.f) ? -1.f : 1.f;
    cntPolyA.normal = polySpinA * glm::normalize(glm::vec2(-vecSide.y, vecSide.x));
  }
  else
  {
    if (!cross_line_line(ptCrossBegin, ptsB[iBbeginM1], ptsB[iBbegin], ptsA[iAbeginM1], ptsA[iAbegin]) &&
        !cross_line_line(ptCrossBegin, ptsB[iBbeginM1], ptsB[iBbegin], ptsA[iAendM1],   ptsA[iAend]))
      return poly_poly_general(cntPolyA, ptsA, ptsB);

    if (!cross_line_line(ptCrossEnd, ptsB[iBendM1], ptsB[iBend], ptsA[iAendM1],   ptsA[iAend]) &&
        !cross_line_line(ptCrossEnd, ptsB[iBendM1], ptsB[iBend], ptsA[iAbeginM1], ptsA[iAbegin]))
      return poly_poly_general(cntPolyA, ptsA, ptsB);

    glm::vec2 vecSide = ptCrossEnd - ptCrossBegin;
    const float polySpin = (tri_spin(ptsB[0],ptsB[1],ptsB[2]) > 0.f) ? 1.f : -1.f;

    if (vecSide == glm::vec2(0.f)) // the polygons just touch each other
      return poly_poly_general(cntPolyA, ptsA, ptsB);
    cntPolyA.normal = polySpin * glm::normalize(glm::vec2(-vecSide.y, vecSide.x));
  }

  // compute the barycenter
  {
    glm::vec2 ptSum(0.f);
    float aera = 0.f;
    glm::vec2 ptPrev = ptCrossBegin;
    const auto addPoint = [&](const glm::vec2 &pt)
      {
        const float weightCurr = tri_area(ptCrossBegin, ptPrev, pt);
        ptSum += weightCurr * (ptCrossBegin + ptPrev + pt);
        aera += weightCurr;
        ptPrev = pt;
      };
    // turn along {A && B}: ptCrossBegin, points of B, ptCrossEnd, points of A
    for (std::size_t i = 0; i < countInsideB; ++i) addPoint(ptsB[(iBbegin + i) % NptsB]);
    addPoint(ptCrossEnd);
    const bool sameSpin = countInsideB == 0 || (tri_spin(ptsA[0],ptsA[1],ptsA[2]) > 0.f) == (tri_spin(ptsB[0],ptsB[1],ptsB[2]) > 0.f);
    for (std::size_t i = 0; i < countInsideA; ++i) addPoint(ptsA[(iAbegin + (sameSpin ? i : countInsideA - 1 - i)) % NptsA]);
    cntPolyA.pt = aera > 0.f ? ptSum / ( 3.f * aera) : ptCrossBegin;
  }

  // compute the penetration
  {
    float maxCoord = glm::dot(ptCrossBegin, cntPolyA.normal); // == glm::dot(ptCrossEnd, cntPolyA.normal)
    float minCoord = maxCoord;

    for (std::size_t iB = 0; iB < NptsB; ++iB)
    {
      if (ptsBInside[iB] == 0) continue;
      const float coord = glm::dot(ptsB[iB], cntPolyA.normal);
      if (coord > maxCoord) maxCoord = coord;
      if (coord < minCoord) minCoord = coord;
    }
    for (std::size_t iA = 0; iA < NptsA; ++iA)
    {
      if (ptsAInside[iA] == 0) continue;
      const float coord = glm::dot(ptsA[iA], cntPolyA.normal);
      if (coord > maxCoord) maxCoord = coord;
      if (coord < minCoord) minCoord = coord;
    }

    cntPolyA.penet = maxCoord - minCoord;
  }

  return true;
}


// ============================================================================

bool s_contact2D::raytrace_ydown(s_contact2D &hitInfo,
                                 const glm::vec2 &origin, const glm::vec2 &direction,
                                 float limy)
{
  TRE_ASSERT(fabsf(glm::length(direction) - 1.f) <= 1.e-6f);

  if (direction.y >= 0)
    return false;

  hitInfo.penet = (limy - origin.y) / direction.y;
  hitInfo.pt = origin + hitInfo.penet * direction;
  hitInfo.normal = glm::vec2(0.f, 1.f);

  return true;
}

// -----------------------------------------------------------------

bool s_contact2D::s_contact2D::raytrace_box(s_contact2D &hitInfo,
                                            const glm::vec2 & origin, const glm::vec2 & direction,
                                            const glm::vec4 & AABB)
{
  TRE_ASSERT(fabsf(glm::length(direction) - 1.f) <= 1.e-6f);

  const glm::vec2 ptA(AABB.x, AABB.y);
  const glm::vec2 ptB(AABB.z, AABB.w);

  if (direction.x < 0.f) // can hit the border:Right
  {
    const glm::vec2 puv = line_project( {0.f, ptA.y - ptB.y}, origin - ptB, direction);
    if (puv.x >= 0.f && puv.x <= 1.f)
    {
      hitInfo.penet = puv.y;
      hitInfo.pt = origin + hitInfo.penet * direction;
      hitInfo.normal = glm::vec2(1.f, 0.f);
      return true;
    }
  }
  if (direction.x > 0.f) // can hit the border:Left
  {
    const glm::vec2 puv = line_project( {0.f, ptB.y - ptA.y}, origin - ptA, direction);
    if (puv.x >= 0.f && puv.x <= 1.f)
    {
      hitInfo.penet = puv.y;
      hitInfo.pt = origin + hitInfo.penet * direction;
      hitInfo.normal = glm::vec2(-1.f, 0.f);
      return true;
    }
  }

  if (direction.y < 0.f) // can hit the border:Top
  {
    const glm::vec2 puv = line_project( {ptA.x - ptB.x, 0.f}, origin - ptB, direction);
    if (puv.x >= 0.f && puv.x <= 1.f)
    {
      hitInfo.penet = puv.y;
      hitInfo.pt = origin + hitInfo.penet * direction;
      hitInfo.normal = glm::vec2(0.f, 1.f);
      return true;
    }
  }
  if (direction.y > 0.f) // can hit the border:Bottom
  {
    const glm::vec2 puv = line_project( {ptB.x - ptA.x, 0.f}, origin - ptA, direction);
    if (puv.x >= 0.f && puv.x <= 1.f)
    {
      hitInfo.penet = puv.y;
      hitInfo.pt = origin + hitInfo.penet * direction;
      hitInfo.normal = glm::vec2(0.f, -1.f);
      return true;
    }
  }

  return false;
}

// -----------------------------------------------------------------

bool s_contact2D::raytrace_circle(s_contact2D &hitInfo,
                                  const glm::vec2 & origin, const glm::vec2 &direction,
                                  const glm::vec2 & center, const float radius)
{
    TRE_ASSERT(fabsf(glm::length(direction) - 1.f) <= 1.e-6f);

  const glm::vec2 v0C = center -  origin;

  const glm::vec2 nDireciton = glm::normalize(glm::vec2(-direction.y, direction.x));

  const glm::vec2 coordUV = line_project(direction, v0C, nDireciton); // can be inlined and simplified !

  const float delta = coordUV.y * coordUV.y - radius * radius;
  if (delta > 0.f)
    return false;

  const float cd = sqrtf(-delta);

  hitInfo.penet = coordUV.x - cd;
  hitInfo.pt =  origin + hitInfo.penet * direction;
  hitInfo.normal = glm::normalize(hitInfo.pt - center);

  if (glm::dot(hitInfo.normal, direction) > 0.f)
  {
    hitInfo.penet = coordUV.x + cd;
    hitInfo.pt =  origin + hitInfo.penet * direction;
    hitInfo.normal = glm::normalize(hitInfo.pt - center);
  }

  TRE_ASSERT(glm::dot(hitInfo.normal, direction) <= 0.f);
  return true;
}

// -----------------------------------------------------------------

bool s_contact2D::raytrace_poly(s_contact2D &hitInfo,
                                const glm::vec2 &origin, const glm::vec2 &direction,
                                const std::vector<glm::vec2> &pts)
{
  TRE_ASSERT(fabsf(glm::length(direction) - 1.f) <= 1.e-6f);

  const std::size_t Npts = pts.size();
  TRE_ASSERT(Npts >= 3);

  const bool polySpin = tri_spin(pts[0],pts[1],pts[2]) > 0.f;
  const float signSpin = polySpin ? 1.f : -1.f;

  const glm::vec2 directTangent = signSpin * glm::vec2(-direction.y, direction.x);

  const glm::vec2 *prevPt = &pts[Npts - 1];
  for (const glm::vec2 &currPt : pts)
  {
    const glm::vec2 vAB = currPt - *prevPt;
    if (glm::dot(vAB, directTangent) < 0.f)
    {
      const glm::vec2 cUV = line_project(vAB, origin - *prevPt, direction);
      if (cUV.x >= 0.f && cUV.x <= 1.f)
      {
        hitInfo.penet = cUV.y;
        hitInfo.pt = origin + hitInfo.penet * direction;
        hitInfo.normal = signSpin * glm::normalize(glm::vec2(vAB.y, -vAB.x));
        return true;
      }
    }
    prevPt = &currPt;
  }

  return false;
}

} // namespace

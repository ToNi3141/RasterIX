// RasterIX
// https://github.com/ToNi3141/RasterIX
// Copyright (c) 2023 ToNi3141

// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.

// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.

// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.

#ifndef CLIPPER_HPP
#define CLIPPER_HPP

#include "TransformingVertexParameter.hpp"
#include "math/Vec.hpp"
#include <array>
#include <tcb/span.hpp>

namespace rr
{

class Clipper
{
public:
    enum class Position
    {
        Inside,
        Outside,
        Intersecting
    };

    // Each clipping plane can potentially introduce one more vertex. A triangle contains 3 vertexes, plus 6 possible planes, results in 9 vertexes.
    using ClipList = std::array<TransformingVertexParameter, 9>;

    static tcb::span<TransformingVertexParameter> clip(ClipList& __restrict list, ClipList& __restrict listBuffer);

    static Position isIntersecting(const Vec4& v0, const Vec4& v1, const Vec4& v2)
    {
        const OutCode oc0 = outCode(v0);
        const OutCode oc1 = outCode(v1);
        const OutCode oc2 = outCode(v2);

        if (oc0 & oc1 & oc2)
        {
            return Position::Outside;
        }
        else if ((oc0 | oc1 | oc2) == OutCode::OC_NONE)
        {
            return Position::Inside;
        }
        else
        {
            return Position::Intersecting;
        }
    }

private:
    enum OutCode
    {
        OC_NONE = 0x00,
        OC_NEAR = 0x01,
        OC_FAR = 0x02,
        OC_TOP = 0x04,
        OC_BOTTOM = 0x08,
        OC_LEFT = 0x10,
        OC_RIGHT = 0x20
    };

    static std::size_t clipAgainstPlane(ClipList& __restrict listOut,
        const OutCode clipPlane,
        const ClipList& listIn,
        const std::size_t listSize);

    static OutCode outCode(const Vec4& v)
    {
        const float w = v[3];
        const bool left = v[0] < -w;
        const bool right = v[0] > w;
        const bool bottom = v[1] < -w;
        const bool top = v[1] > w;
        const bool near = v[2] < -w;
        const bool far = v[2] > w;

        const OutCode leftOc = (left) ? OutCode::OC_LEFT : OutCode::OC_NONE;
        const OutCode rightOc = (right) ? OutCode::OC_RIGHT : OutCode::OC_NONE;
        const OutCode bottomOc = (bottom) ? OutCode::OC_BOTTOM : OutCode::OC_NONE;
        const OutCode topOc = (top) ? OutCode::OC_TOP : OutCode::OC_NONE;
        const OutCode nearOc = (near) ? OutCode::OC_NEAR : OutCode::OC_NONE;
        const OutCode farOc = (far) ? OutCode::OC_FAR : OutCode::OC_NONE;

        return static_cast<OutCode>(leftOc | rightOc | bottomOc | topOc | nearOc | farOc);
    }

    static float planeDistance(const Vec4& v, const OutCode plane)
    {
        switch (plane)
        {
        case OutCode::OC_LEFT:
            return v[0] + v[3];
        case OutCode::OC_RIGHT:
            return v[3] - v[0];
        case OutCode::OC_BOTTOM:
            return v[1] + v[3];
        case OutCode::OC_TOP:
            return v[3] - v[1];
        case OutCode::OC_NEAR:
            return v[2] + v[3];
        case OutCode::OC_FAR:
            return v[3] - v[2];
        default:
            return 0.0f;
        }
    }

    friend Clipper::OutCode operator|=(Clipper::OutCode& lhs, Clipper::OutCode rhs);
};

inline Clipper::OutCode operator|=(Clipper::OutCode& lhs, Clipper::OutCode rhs)
{
    return lhs = static_cast<Clipper::OutCode>(static_cast<uint32_t>(lhs) | static_cast<uint32_t>(rhs));
}

} // namespace rr

#endif // CLIPPER_HPP

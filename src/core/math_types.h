#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace psl
{
    constexpr float kPi = 3.14159265358979323846f;

    inline float radians(float degrees)
    {
        return degrees * (kPi / 180.0f);
    }

    inline float degrees(float radians_value)
    {
        return radians_value * (180.0f / kPi);
    }

    inline float saturate(float value)
    {
        return std::clamp(value, 0.0f, 1.0f);
    }

    inline float lerp(float a, float b, float t)
    {
        return a + (b - a) * t;
    }

    struct Vec2
    {
        float x = 0.0f;
        float y = 0.0f;

        Vec2() = default;

        Vec2(float x_, float y_)
            : x(x_)
            , y(y_)
        {
        }
    };

    struct Vec3
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;

        Vec3() = default;

        Vec3(float x_, float y_, float z_)
            : x(x_)
            , y(y_)
            , z(z_)
        {
        }

        Vec3 operator+(const Vec3& other) const
        {
            return { x + other.x, y + other.y, z + other.z };
        }

        Vec3 operator-(const Vec3& other) const
        {
            return { x - other.x, y - other.y, z - other.z };
        }

        Vec3 operator*(float scale) const
        {
            return { x * scale, y * scale, z * scale };
        }

        Vec3 operator/(float scale) const
        {
            return { x / scale, y / scale, z / scale };
        }

        Vec3& operator+=(const Vec3& other)
        {
            x += other.x;
            y += other.y;
            z += other.z;
            return *this;
        }

        Vec3& operator-=(const Vec3& other)
        {
            x -= other.x;
            y -= other.y;
            z -= other.z;
            return *this;
        }

        Vec3& operator*=(float scale)
        {
            x *= scale;
            y *= scale;
            z *= scale;
            return *this;
        }
    };

    inline float dot(const Vec3& a, const Vec3& b)
    {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }

    inline Vec3 cross(const Vec3& a, const Vec3& b)
    {
        return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
    }

    inline float length(const Vec3& v)
    {
        return std::sqrt(dot(v, v));
    }

    inline Vec3 normalize(const Vec3& v)
    {
        float len = length(v);
        if (len < 1.0e-8f)
        {
            return { 0.0f, 0.0f, 1.0f };
        }
        return v / len;
    }

    struct Vec4
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        float w = 0.0f;

        Vec4() = default;

        Vec4(float x_, float y_, float z_, float w_)
            : x(x_)
            , y(y_)
            , z(z_)
            , w(w_)
        {
        }

        Vec4 operator+(const Vec4& other) const
        {
            return { x + other.x, y + other.y, z + other.z, w + other.w };
        }

        Vec4 operator-(const Vec4& other) const
        {
            return { x - other.x, y - other.y, z - other.z, w - other.w };
        }

        Vec4 operator*(float scale) const
        {
            return { x * scale, y * scale, z * scale, w * scale };
        }

        Vec3 xyz() const
        {
            return { x, y, z };
        }

        Vec2 xy() const
        {
            return { x, y };
        }

        bool operator==(const Vec4& other) const
        {
            return x == other.x && y == other.y && z == other.z && w == other.w;
        }
    };

    struct Mat4
    {
        float m[4][4]{};

        static Mat4 identity()
        {
            Mat4 result;
            for (int i = 0; i < 4; ++i)
            {
                result.m[i][i] = 1.0f;
            }
            return result;
        }

        Vec4 row(int index) const
        {
            return { m[index][0], m[index][1], m[index][2], m[index][3] };
        }
    };

    inline Mat4 operator*(const Mat4& a, const Mat4& b)
    {
        Mat4 result;
        for (int i = 0; i < 4; ++i)
        {
            for (int j = 0; j < 4; ++j)
            {
                float sum = 0.0f;
                for (int k = 0; k < 4; ++k)
                {
                    sum += a.m[i][k] * b.m[k][j];
                }
                result.m[i][j] = sum;
            }
        }
        return result;
    }

    inline Vec4 operator*(const Vec4& v, const Mat4& m)
    {
        return {
            v.x * m.m[0][0] + v.y * m.m[1][0] + v.z * m.m[2][0] + v.w * m.m[3][0],
            v.x * m.m[0][1] + v.y * m.m[1][1] + v.z * m.m[2][1] + v.w * m.m[3][1],
            v.x * m.m[0][2] + v.y * m.m[1][2] + v.z * m.m[2][2] + v.w * m.m[3][2],
            v.x * m.m[0][3] + v.y * m.m[1][3] + v.z * m.m[2][3] + v.w * m.m[3][3],
        };
    }

    inline Mat4 inverse(const Mat4& matrix)
    {
        const float* a = &matrix.m[0][0];
        float inv[16];

        inv[0] = a[5] * a[10] * a[15] - a[5] * a[11] * a[14] - a[9] * a[6] * a[15] + a[9] * a[7] * a[14] + a[13] * a[6] * a[11]
            - a[13] * a[7] * a[10];
        inv[4] = -a[4] * a[10] * a[15] + a[4] * a[11] * a[14] + a[8] * a[6] * a[15] - a[8] * a[7] * a[14] - a[12] * a[6] * a[11]
            + a[12] * a[7] * a[10];
        inv[8] = a[4] * a[9] * a[15] - a[4] * a[11] * a[13] - a[8] * a[5] * a[15] + a[8] * a[7] * a[13] + a[12] * a[5] * a[11] - a[12] * a[7] * a[9];
        inv[12] = -a[4] * a[9] * a[14] + a[4] * a[10] * a[13] + a[8] * a[5] * a[14] - a[8] * a[6] * a[13] - a[12] * a[5] * a[10]
            + a[12] * a[6] * a[9];
        inv[1] = -a[1] * a[10] * a[15] + a[1] * a[11] * a[14] + a[9] * a[2] * a[15] - a[9] * a[3] * a[14] - a[13] * a[2] * a[11]
            + a[13] * a[3] * a[10];
        inv[5] = a[0] * a[10] * a[15] - a[0] * a[11] * a[14] - a[8] * a[2] * a[15] + a[8] * a[3] * a[14] + a[12] * a[2] * a[11]
            - a[12] * a[3] * a[10];
        inv[9] = -a[0] * a[9] * a[15] + a[0] * a[11] * a[13] + a[8] * a[1] * a[15] - a[8] * a[3] * a[13] - a[12] * a[1] * a[11] + a[12] * a[3] * a[9];
        inv[13] = a[0] * a[9] * a[14] - a[0] * a[10] * a[13] - a[8] * a[1] * a[14] + a[8] * a[2] * a[13] + a[12] * a[1] * a[10] - a[12] * a[2] * a[9];
        inv[2] = a[1] * a[6] * a[15] - a[1] * a[7] * a[14] - a[5] * a[2] * a[15] + a[5] * a[3] * a[14] + a[13] * a[2] * a[7] - a[13] * a[3] * a[6];
        inv[6] = -a[0] * a[6] * a[15] + a[0] * a[7] * a[14] + a[4] * a[2] * a[15] - a[4] * a[3] * a[14] - a[12] * a[2] * a[7] + a[12] * a[3] * a[6];
        inv[10] = a[0] * a[5] * a[15] - a[0] * a[7] * a[13] - a[4] * a[1] * a[15] + a[4] * a[3] * a[13] + a[12] * a[1] * a[7] - a[12] * a[3] * a[5];
        inv[14] = -a[0] * a[5] * a[14] + a[0] * a[6] * a[13] + a[4] * a[1] * a[14] - a[4] * a[2] * a[13] - a[12] * a[1] * a[6] + a[12] * a[2] * a[5];
        inv[3] = -a[1] * a[6] * a[11] + a[1] * a[7] * a[10] + a[5] * a[2] * a[11] - a[5] * a[3] * a[10] - a[9] * a[2] * a[7] + a[9] * a[3] * a[6];
        inv[7] = a[0] * a[6] * a[11] - a[0] * a[7] * a[10] - a[4] * a[2] * a[11] + a[4] * a[3] * a[10] + a[8] * a[2] * a[7] - a[8] * a[3] * a[6];
        inv[11] = -a[0] * a[5] * a[11] + a[0] * a[7] * a[9] + a[4] * a[1] * a[11] - a[4] * a[3] * a[9] - a[8] * a[1] * a[7] + a[8] * a[3] * a[5];
        inv[15] = a[0] * a[5] * a[10] - a[0] * a[6] * a[9] - a[4] * a[1] * a[10] + a[4] * a[2] * a[9] + a[8] * a[1] * a[6] - a[8] * a[2] * a[5];

        const float determinant = a[0] * inv[0] + a[1] * inv[4] + a[2] * inv[8] + a[3] * inv[12];
        if (std::abs(determinant) < 1.0e-12f)
        {
            return Mat4::identity();
        }
        const float inv_determinant = 1.0f / determinant;
        Mat4 result;
        float* out = &result.m[0][0];
        for (int i = 0; i < 16; ++i)
        {
            out[i] = inv[i] * inv_determinant;
        }
        return result;
    }

    inline Mat4 translation(const Vec3& t)
    {
        Mat4 result = Mat4::identity();
        result.m[3][0] = t.x;
        result.m[3][1] = t.y;
        result.m[3][2] = t.z;
        return result;
    }

    inline Mat4 scaling(const Vec3& s)
    {
        Mat4 result = Mat4::identity();
        result.m[0][0] = s.x;
        result.m[1][1] = s.y;
        result.m[2][2] = s.z;
        return result;
    }

    inline Mat4 rotation_euler(const Vec3& degrees)
    {
        const float rx = degrees.x * kPi / 180.0f;
        const float ry = degrees.y * kPi / 180.0f;
        const float rz = degrees.z * kPi / 180.0f;

        auto rotate = [&](const Vec3& value) {
            Vec3 result = value;
            float c = std::cos(rx);
            float s = std::sin(rx);
            result = { result.x, result.y * c - result.z * s, result.y * s + result.z * c };
            c = std::cos(ry);
            s = std::sin(ry);
            result = { result.x * c + result.z * s, result.y, -result.x * s + result.z * c };
            c = std::cos(rz);
            s = std::sin(rz);
            result = { result.x * c - result.y * s, result.x * s + result.y * c, result.z };
            return result;
        };

        Mat4 result = Mat4::identity();
        const Vec3 x = rotate({ 1.0f, 0.0f, 0.0f });
        const Vec3 y = rotate({ 0.0f, 1.0f, 0.0f });
        const Vec3 z = rotate({ 0.0f, 0.0f, 1.0f });
        result.m[0][0] = x.x;
        result.m[0][1] = x.y;
        result.m[0][2] = x.z;
        result.m[0][3] = 0.0f;
        result.m[1][0] = y.x;
        result.m[1][1] = y.y;
        result.m[1][2] = y.z;
        result.m[1][3] = 0.0f;
        result.m[2][0] = z.x;
        result.m[2][1] = z.y;
        result.m[2][2] = z.z;
        result.m[2][3] = 0.0f;
        result.m[3][0] = 0.0f;
        result.m[3][1] = 0.0f;
        result.m[3][2] = 0.0f;
        result.m[3][3] = 1.0f;
        return result;
    }

    inline Mat4 look_at_lh(const Vec3& eye, const Vec3& target, const Vec3& up)
    {
        Vec3 zaxis = normalize(target - eye);
        Vec3 xaxis = normalize(cross(up, zaxis));
        Vec3 yaxis = cross(zaxis, xaxis);

        Mat4 result = Mat4::identity();
        result.m[0][0] = xaxis.x;
        result.m[0][1] = yaxis.x;
        result.m[0][2] = zaxis.x;
        result.m[0][3] = 0.0f;
        result.m[1][0] = xaxis.y;
        result.m[1][1] = yaxis.y;
        result.m[1][2] = zaxis.y;
        result.m[1][3] = 0.0f;
        result.m[2][0] = xaxis.z;
        result.m[2][1] = yaxis.z;
        result.m[2][2] = zaxis.z;
        result.m[2][3] = 0.0f;
        result.m[3][0] = -dot(xaxis, eye);
        result.m[3][1] = -dot(yaxis, eye);
        result.m[3][2] = -dot(zaxis, eye);
        result.m[3][3] = 1.0f;
        return result;
    }

    inline Mat4 perspective_fov_lh(float fov_y, float aspect, float z_near, float z_far)
    {
        float y_scale = 1.0f / std::tan(fov_y * 0.5f);
        float x_scale = y_scale / std::max(aspect, 0.0001f);
        float range = std::max(z_far - z_near, 0.0001f);

        Mat4 result;
        result.m[0][0] = x_scale;
        result.m[1][1] = y_scale;
        result.m[2][2] = z_far / range;
        result.m[2][3] = 1.0f;
        result.m[3][2] = -z_near * z_far / range;
        return result;
    }

    inline Mat4 ortho_lh(float width, float height, float z_near, float z_far)
    {
        float range = std::max(z_far - z_near, 0.0001f);
        Mat4 result = Mat4::identity();
        result.m[0][0] = 2.0f / std::max(width, 0.0001f);
        result.m[1][1] = 2.0f / std::max(height, 0.0001f);
        result.m[2][2] = 1.0f / range;
        result.m[3][0] = -1.0f;
        result.m[3][1] = -1.0f;
        result.m[3][2] = -z_near / range;
        return result;
    }

    struct Camera
    {
        Vec3 target{ 0.0f, 0.0f, 0.0f };
        float yaw_degrees = -90.0f;
        float pitch_degrees = -15.0f;
        float distance = 300.0f;
        float fov_degrees = 60.0f;
        float near_plane = 1.0f;
        float far_plane = 12000.0f;

        Vec3 eye;
        Vec3 forward{ 0.0f, 1.0f, 0.0f };
        Vec3 up{ 0.0f, 0.0f, 1.0f };

        void update()
        {
            float yaw = radians(yaw_degrees);
            float pitch = radians(pitch_degrees);
            float cos_pitch = std::cos(pitch);
            forward = normalize({ cos_pitch * std::cos(yaw), cos_pitch * std::sin(yaw), std::sin(pitch) });
            eye = target - forward * distance;
        }

        Mat4 view() const
        {
            return look_at_lh(eye, eye + forward, up);
        }

        Mat4 projection(float aspect) const
        {
            return perspective_fov_lh(radians(fov_degrees), aspect, near_plane, far_plane);
        }
    };

    inline uint32_t pack_color(float r, float g, float b, float a)
    {
        auto channel = [](float value) { return static_cast<uint32_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f); };
        return (channel(a) << 24) | (channel(r) << 16) | (channel(g) << 8) | channel(b);
    }

    inline Vec3 spherical_direction(float azimuth_degrees, float elevation_degrees)
    {
        float azimuth = radians(azimuth_degrees);
        float elevation = radians(elevation_degrees);
        float cos_elevation = std::cos(elevation);
        return normalize({ cos_elevation * std::cos(azimuth), cos_elevation * std::sin(azimuth), std::sin(elevation) });
    }
} // namespace psl

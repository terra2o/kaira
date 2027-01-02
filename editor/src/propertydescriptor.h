// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <kaira/shared/math.hpp>

#include <QString>

#include <functional>
#include <string>
#include <utility>
#include <vector>

enum class PropertyKind {
    Bool,
    Int,
    Float,
    Vec2,
    ColorRgb,
    ColorRgba,
    Enum,
    AssetPath,
};

struct EnumOption {
    QString label;
    int value = 0;
};

/// schema entry describing one editable field of a component for generic inspector forms
template<typename T>
struct PropertyDescriptor {
    PropertyKind kind = PropertyKind::Float;
    QString label;
    QString placeholder;
    double defaultValue = 0.0;
    double defaultY = 0.0;
    double minValue = -1000000.0;
    double maxValue = 1000000.0;
    double step = 0.1;
    QString fileFilter;
    QString browseTitle;
    QString browseTooltip;
    QString outsideProjectError;
    std::vector<EnumOption> enumOptions;

    std::function<bool(const T &)> getBool;
    std::function<void(T &, bool)> setBool;
    std::function<int(const T &)> getInt;
    std::function<void(T &, int)> setInt;
    std::function<float(const T &)> getFloat;
    std::function<void(T &, float)> setFloat;
    std::function<kaira::shared::Vec2(const T &)> getVec2;
    std::function<void(T &, kaira::shared::Vec2)> setVec2;
    std::function<kaira::shared::Vec4(const T &)> getColor;
    std::function<void(T &, kaira::shared::Vec4)> setColor;
    std::function<std::string(const T &)> getString;
    std::function<void(T &, const std::string &)> setString;
};

template<typename T>
inline PropertyDescriptor<T> boolField(QString label, bool T::*member)
{
    PropertyDescriptor<T> d;
    d.kind = PropertyKind::Bool;
    d.label = std::move(label);
    d.getBool = [member](const T &c) {
        return c.*member;
    };
    d.setBool = [member](T &c, bool v) {
        c.*member = v;
    };
    return d;
}

template<typename T>
inline PropertyDescriptor<T> intField(QString label, int T::*member, int defaultValue = 0, int minValue = -1000000, int maxValue = 1000000, int step = 1)
{
    PropertyDescriptor<T> d;
    d.kind = PropertyKind::Int;
    d.label = std::move(label);
    d.defaultValue = defaultValue;
    d.minValue = minValue;
    d.maxValue = maxValue;
    d.step = step;
    d.getInt = [member](const T &c) {
        return c.*member;
    };
    d.setInt = [member](T &c, int v) {
        c.*member = v;
    };
    return d;
}

template<typename T>
inline PropertyDescriptor<T>
floatField(QString label, float T::*member, double defaultValue, double step = 0.1, double minValue = -1000000.0, double maxValue = 1000000.0)
{
    PropertyDescriptor<T> d;
    d.kind = PropertyKind::Float;
    d.label = std::move(label);
    d.defaultValue = defaultValue;
    d.step = step;
    d.minValue = minValue;
    d.maxValue = maxValue;
    d.getFloat = [member](const T &c) {
        return c.*member;
    };
    d.setFloat = [member](T &c, float v) {
        c.*member = v;
    };
    return d;
}

template<typename T>
inline PropertyDescriptor<T> vec2Field(QString label, kaira::shared::Vec2 T::*member, double defaultX = 0.0, double defaultY = 0.0, double step = 0.1)
{
    PropertyDescriptor<T> d;
    d.kind = PropertyKind::Vec2;
    d.label = std::move(label);
    d.defaultValue = defaultX;
    d.defaultY = defaultY;
    d.step = step;
    d.getVec2 = [member](const T &c) {
        return c.*member;
    };
    d.setVec2 = [member](T &c, kaira::shared::Vec2 v) {
        c.*member = v;
    };
    return d;
}

template<typename T>
inline PropertyDescriptor<T> colorRgbField(QString label, kaira::shared::Vec4 T::*member)
{
    PropertyDescriptor<T> d;
    d.kind = PropertyKind::ColorRgb;
    d.label = std::move(label);
    d.getColor = [member](const T &c) {
        return c.*member;
    };
    d.setColor = [member](T &c, kaira::shared::Vec4 v) {
        c.*member = v;
    };
    return d;
}

template<typename T>
inline PropertyDescriptor<T> colorRgbaField(QString label, kaira::shared::Vec4 T::*member)
{
    PropertyDescriptor<T> d;
    d.kind = PropertyKind::ColorRgba;
    d.label = std::move(label);
    d.getColor = [member](const T &c) {
        return c.*member;
    };
    d.setColor = [member](T &c, kaira::shared::Vec4 v) {
        c.*member = v;
    };
    return d;
}

template<typename T, typename EnumT>
inline PropertyDescriptor<T> enumField(QString label, EnumT T::*member, std::vector<EnumOption> options)
{
    PropertyDescriptor<T> d;
    d.kind = PropertyKind::Enum;
    d.label = std::move(label);
    d.enumOptions = std::move(options);
    d.getInt = [member](const T &c) {
        return static_cast<int>(c.*member);
    };
    d.setInt = [member](T &c, int v) {
        c.*member = static_cast<EnumT>(v);
    };
    return d;
}

template<typename T>
inline PropertyDescriptor<T> assetPathField(QString label,
                                            std::string T::*member,
                                            QString placeholder,
                                            QString browseTitle,
                                            QString browseTooltip,
                                            QString fileFilter,
                                            QString outsideProjectError)
{
    PropertyDescriptor<T> d;
    d.kind = PropertyKind::AssetPath;
    d.label = std::move(label);
    d.placeholder = std::move(placeholder);
    d.browseTitle = std::move(browseTitle);
    d.browseTooltip = std::move(browseTooltip);
    d.fileFilter = std::move(fileFilter);
    d.outsideProjectError = std::move(outsideProjectError);
    d.getString = [member](const T &c) {
        return c.*member;
    };
    d.setString = [member](T &c, const std::string &v) {
        c.*member = v;
    };
    return d;
}

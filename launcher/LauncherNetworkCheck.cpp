// SPDX-License-Identifier: GPL-3.0-only
/*
 *  PineconeMC - Minecraft Launcher
 *  Copyright (C) 2026 Octol1ttle <l1ttleofficial@outlook.com>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "LauncherNetworkCheck.h"

#include "Application.h"
#include "net/HttpMetaCache.h"
#include "settings/SettingsObject.h"

LauncherNetworkCheck::LauncherNetworkCheck(QNetworkAccessManager* network)
{
    m_network = network;

    if (QDate::currentDate() >= QDate(2028, 01, 01)) {
        qCritical() << "Someone is still using this launcher in 2028. To combat domain hijacking, we will now force Freesm Launcher servers";

        m_result = Result::UseFreesmLauncher;
        finished();
        return;
    }

    // These are the existing Pinecone service endpoints; replace them when GC Launcher has its own mirrors.
    static auto s_urlToResult = std::array{
        std::pair{ QUrl("https://pineconemc.ru"), Result::UsePrimary },
        std::pair{ QUrl("https://pineconemc.github.io"), Result::UseNewFallback },
        std::pair{ QUrl("https://freesmlauncher.org"), Result::UseFreesmLauncher },
    };
    for (auto& [url, result] : s_urlToResult) {
        launchRequest(url, result);
    }
}

QMap<LauncherNetworkCheck::Result, QString> LauncherNetworkCheck::metaUrls()
{
    return {
        { Result::UsePrimary, "" },
        { Result::UseNewFallback, "https://pineconemc.github.io/meta/v1/" },
        { Result::UseFreesmLauncher, "https://meta.freesmlauncher.org/v1" },
    };
}

QMap<LauncherNetworkCheck::Result, QString> LauncherNetworkCheck::fmlLibsUrls()
{
    return {
        { Result::UsePrimary, "" },
        { Result::UseNewFallback, "https://pineconemc.github.io/files/fmllibs/" },
        { Result::UseFreesmLauncher, "https://files.prismlauncher.org/fmllibs/" },
    };
}

QMap<LauncherNetworkCheck::Result, QString> LauncherNetworkCheck::newsUrls()
{
    return {
        { Result::UsePrimary, "" },
        { Result::UseNewFallback, "https://pineconemc.github.io/feed/feed.xml" },
    };
}

QMap<LauncherNetworkCheck::Result, QString> LauncherNetworkCheck::translationsUrls()
{
    return {
        { Result::UsePrimary, "" },
        { Result::UseNewFallback, "https://pineconemc.github.io/i18n" },
        { Result::UseFreesmLauncher, "https://i18n.prismlauncher.org" },
    };
}

QString LauncherNetworkCheck::activeMetaUrl(const QString& defaultValue) const
{
    return metaUrls().value(m_result, defaultValue);
}

QString LauncherNetworkCheck::activeFmlLibsUrl(const QString& defaultValue) const
{
    return fmlLibsUrls().value(m_result, defaultValue);
}

void LauncherNetworkCheck::launchRequest(const QUrl& url, Result ifSuccess)
{
    QNetworkRequest request(url);
    request.setTransferTimeout(std::chrono::seconds(3));
    request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    auto* reply = m_network->head(request);
    m_pendingRequests++;

    qInfo() << "[LauncherNetworkCheck] Checking" << url;
    connect(reply, &QNetworkReply::finished, this, [this, reply, ifSuccess] {
        m_pendingRequests--;

        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        qInfo() << "[LauncherNetworkCheck]" << reply->url() << "result:" << reply->error() << status;
        if (reply->error() == QNetworkReply::NoError && status < 400 && ifSuccess < m_result) {
            m_result = ifSuccess;
        }
        reply->deleteLater();

        if (!m_finished && (m_pendingRequests == 0 || m_result == Result::UsePrimary)) {
            qInfo() << "[LauncherNetworkCheck] Final result:" << m_result;
            finished();
            m_finished = true;
        }
    });
}

bool LauncherNetworkCheck::handleUrlOverride(const QString& overrideName, const QMap<Result, QString>& urlMap) const
{
    if (!urlMap.contains(m_result)) {
        return false;
    }
    const QString newOverride = urlMap.value(m_result);

    auto* settings = APPLICATION->settings();
    const auto currentOverride = settings->get(overrideName).toString();
    if (currentOverride == newOverride) {
        return false;
    }
    if (!currentOverride.isEmpty() && !urlMap.values().contains(currentOverride)) {
        return false;
    }

    settings->set(overrideName, newOverride);
    qInfo() << "[LauncherNetworkCheck] Updated setting" << overrideName << "to" << newOverride;
    return true;
}

void LauncherNetworkCheck::finished(bool ignoreAutoServers)
{
    if (!ignoreAutoServers && !APPLICATION->settings()->get("AutoSwitchServers").toBool()) {
        qInfo() << "[LauncherNetworkCheck] Automatic server switching is disabled";
        return;
    }

    if (handleUrlOverride("MetaURLOverride", metaUrls())) {
        if (!APPLICATION->metacache()->softEvict()) {
            qWarning() << "[LauncherNetworkCheck] Could not evict metacache during automatic meta switch";
        }
        APPLICATION->metacache()->SaveNow();
    }

    std::ignore = handleUrlOverride("LegacyFMLLibsURLOverride", fmlLibsUrls());

    if (const auto newsUrls = this->newsUrls(); newsUrls.contains(m_result)) {
        emit shouldReloadNews(newsUrls.value(m_result));
    }
}

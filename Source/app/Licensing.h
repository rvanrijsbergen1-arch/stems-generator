#pragma once
// Licensing for Stems Generator (copied from Hard Dance Break Maker): a 3-day trial, then the SGEN serial code from the order e-mail
// (activate / validate / deactivate through the Ephoric license server at www.ephoric.nl, which needs no secret in
// the plugin; it answers in the same JSON shape as the Lemon Squeezy License API).
//
// - The trial starts the first time the plugin runs on a computer; its start is kept in two places, so deleting
//   one file does not restart it, and a clock set back in time does not extend it.
// - An activated serial is stored per computer (signed with a checksum tied to this computer, so a copied or edited
//   file is not accepted) and works offline. It is re-checked online every 7 days; after 30 days without a
//   successful check the plugin asks to go online once. A serial that was disabled (refund) stops working.
// - A serial works on 2 computers at a time; Deactivate frees a computer slot. The same computer activating again
//   gets its own slot back (the server recognises it by an anonymous device hash).
// - A key is only accepted for the configured store and product.
// - The trial is also registered on the server (per anonymous computer id), so deleting the local files, a new
//   user account or reinstalling does not give a new trial; a third copy of the trial start is kept in the
//   registry (Windows) or the preferences folder (macOS).
// - Update notice: when the plugin starts it asks www.ephoric.nl/api/version for the latest version; a licensed
//   user with an older version sees "UPDATE x.y.z" in the header, which opens the account page to download it.
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <atomic>
#include <functional>
#include <mutex>

namespace hdmm
{
struct LicenseConfig
{
    // Must match STORE_ID / PRODUCT_ID in the website's functions/_lib/licenses.js. 0 = not configured:
    // any key is refused, so a build can never be unlocked by accident.
    static constexpr juce::int64 storeId = 1;
    static constexpr juce::int64 productId = 7;   // Stems Generator (SGEN-...): still to add to the website (functions/_lib/plugins.js)
    static constexpr const char* serverUrl = "https://www.ephoric.nl/api/license/";
    static constexpr const char* buyUrl = "https://www.ephoric.nl/shop/";
    static constexpr const char* accountUrl = "https://www.ephoric.nl/account/";
    static constexpr const char* versionUrl = "https://www.ephoric.nl/api/version/sgen";
    static constexpr double trialHours = 72.0;
    static constexpr double recheckDays = 7.0;
    static constexpr double offlineGraceDays = 30.0;
};

/** One HTTP call to the license server: endpoint is "activate", "validate" or "deactivate"; returns the JSON body
    (also for 4xx answers) and whether a connection was made at all. */
struct HttpResult { bool connected = false; int status = 0; juce::String body; };
using LicenseTransport = std::function<HttpResult (const juce::String& endpoint, const juce::StringPairArray& form)>;
LicenseTransport licenseServerTransport();

/** This build's version (CMake project version). */
const char* currentVersion();
/** True when version a is newer than b ("1.0.10" > "1.0.9"). */
bool isNewerVersion (const juce::String& a, const juce::String& b);

class LicenseManager
{
public:
    enum class State { Trial, TrialExpired, Licensed, NeedsOnlineCheck };

    struct Options
    {
        juce::File folderA, folderB;                         // two places for the trial start / license file
        juce::String deviceId;                               // this computer
        LicenseTransport transport;                          // network (tests inject a fake server)
        std::function<juce::Time()> clock;                   // now (tests move time)
        juce::int64 storeId = LicenseConfig::storeId, productId = LicenseConfig::productId;
        std::function<juce::String()> fetchVersionJson;     // GET /api/version (tests inject an answer)
        std::function<juce::String()> readExtra;             // third copy of the state (registry / prefs file)
        std::function<void (const juce::String&)> writeExtra;
        juce::String version = currentVersion();
    };
    static Options defaultOptions();

    explicit LicenseManager (Options o = defaultOptions());

    State getState() const;
    bool isUnlocked() const;                                  // trial running or licensed
    double trialHoursLeft() const;
    juce::String statusText() const;                          // one line for the header
    juce::String licensedTo() const;
    juce::String maskedKey() const;

    /** Blocking network calls: run them off the message thread (see LicenseUi in the editor). */
    juce::String activate (const juce::String& key);          // "" on success, else a message for the user
    juce::String deactivate();                                // "" on success
    void revalidateIfDue();                                   // quietly re-checks a stored key when due
    void checkTrialOnline();                                  // blocking: the server's trial start for this computer
    void checkForUpdate();                                    // blocking: asks the server for the latest version
    juce::String availableUpdate() const;                     // newer version number, or "" when up to date
    /** Non-blocking: starts a background update check when the last one is older than kUpdateRecheckHours, so a DAW
        that stays open for days still sees a new release (1.2). Call it from the message thread, e.g. a UI timer. */
    void checkForUpdateIfDue();
    static constexpr double kUpdateRecheckHours = 3.0;

    std::function<void()> onChange;                           // called after any state change (any thread)

private:
    struct Data
    {
        juce::Time trialStart, lastSeen;
        juce::String key, instanceId, customer, email;
        juce::Time lastValidated;
    };
    void load();
    void save();
    juce::String checksum (const juce::String& payload) const;
    juce::String deviceHash() const;
    juce::Time now() const { return opt.clock ? opt.clock() : juce::Time::getCurrentTime(); }
    juce::String checkMeta (const juce::var& json) const;
    void changed();

    Options opt;
    mutable std::recursive_mutex lock;
    Data d;
    bool clockRolledBack = false;
    juce::String latestVersion;
    juce::Time lastUpdateCheck;
    std::atomic<bool> updateCheckRunning { false };
};

/** One manager per process (all plugin instances share the license). */
LicenseManager& sharedLicense();
}

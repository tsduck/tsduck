//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------

#include "tsDektecInputPlugin.h"
#include "tsDektecUtils.h"
#include "tsDektecArgsUtils.h"
#include "tsDektecDevice.h"
#include "tsModulation.h"
#include "tsLNB.h"

// Consider that the first 5 receive() are "initialization". If a full input FIFO is
// observed here, ignore it. Later, a full FIFO indicates a potential packet loss.
#define INIT_RECEIVE_COUNT 5


//----------------------------------------------------------------------------
// Class internals.
//----------------------------------------------------------------------------

class ts::DektecInputPlugin::Guts
{
    TS_NOCOPY(Guts);
public:
    Guts() = default;                          // Constructor.
    bool                is_started = false;    // Device started
    int                 dev_index = -1;        // Dektec device index
    int64_t             serial = -1;           // Dektec device serial number (-1: not specified)
    int                 chan_index = -1;       // Device input channel index
    int                 timeout_ms = -1;       // Receive timeout in milliseconds.
    int                 iostd_value = -1;      // Value parameter for SetIoConfig on I/O standard.
    int                 iostd_subvalue = -1;   // SubValue parameter for SetIoConfig on I/O standard.
    int                 max_fifo_size = DTA_FIFO_SIZE;  // Maximum FIFO size
    int                 opt_fifo_size = 0;     // Requested FIFO size option
    int                 cur_fifo_size = 0;     // Actual current FIFO size
    bool                preload_fifo = false;  // Preload FIFO before starting reception
    DektecDevice        device {};             // Device characteristics
    Dtapi::DtDevice     dtdev {};              // Device descriptor
    Dtapi::DtInpChannel chan {};               // Input channel
    int                 init_cnt = 0;          // Count the first inputs
    BitRate             cur_bitrate = 0;       // Current input bitrate
    bool                got_bitrate = false;   // Got bitrate at least once.
    uint64_t            demod_freq = 0;        // Demodulation frequency in Hz
    Dtapi::DtDemodPars  demod_pars {};         // Demodulation parameters
    std::optional<int>  isi {};                // DVB-S2 Input Stream Id to select (--isi)
    bool                is_dvbs2 = false;      // Demodulation type is one of the DVB-S2 modulations
    Dtapi::DtIpPars2    ip_pars {};            // TS-over-IP parameters
    int                 sat_number = 0;        // Satellite number
    Polarization        polarity = POL_VERTICAL;  // Polarity.
    bool                high_band = false;     // Use LNB high frequency band.
    bool                lnb_setup = false;     // Need LNB setup.
};


//----------------------------------------------------------------------------
// Simple virtual methods.
//----------------------------------------------------------------------------

bool ts::DektecInputPlugin::isRealTime()
{
    return true;
}

size_t ts::DektecInputPlugin::stackUsage() const
{
    return 512 * 1024; // 512 kB
}


//----------------------------------------------------------------------------
// Input constructor
//----------------------------------------------------------------------------

ts::DektecInputPlugin::DektecInputPlugin(TSP* tsp_) :
    InputPlugin(tsp_, u"Receive packets from a Dektec DVB-ASI or demodulator device", u"[options]"),
    _guts(std::make_unique<Guts>())
{
    // Share same option --dvbt-bandwidth for DVB-T2 and DVB-T.
    assert(DTAPI_DVBT2_5MHZ == DTAPI_MOD_DVBT_5MHZ);
    assert(DTAPI_DVBT2_6MHZ == DTAPI_MOD_DVBT_6MHZ);
    assert(DTAPI_DVBT2_7MHZ == DTAPI_MOD_DVBT_7MHZ);
    assert(DTAPI_DVBT2_8MHZ == DTAPI_MOD_DVBT_8MHZ);

    // Declaration of command-line options
    DefineDektecIOStandardArgs(*this);
    DefineDektecIPArgs(*this, true); // true = receive

    option(u"c2-bandwidth", 0, Names {
        {u"6-MHz",  DTAPI_DVBC2_6MHZ},
        {u"8-MHz",  DTAPI_DVBC2_8MHZ},
    });
    help(u"c2-bandwidth",
         u"DVB-C2 demodulators: indicate the DVB-C2 bandwidth. The default is 8-MHz.");

    option(u"channel", 'c', UNSIGNED);
    help(u"channel",
         u"Channel index on the input Dektec device. By default, use the "
         u"first input channel on the device.");

    option(u"code-rate", 0, Names {
        {u"auto", DTAPI_MOD_CR_AUTO}, // auto detect
        {u"1/2",  DTAPI_MOD_1_2},     // DVB-S, S2, T
        {u"1/3",  DTAPI_MOD_1_3},     // DVB-S2
        {u"1/4",  DTAPI_MOD_1_4},     // DVB-S2
        {u"2/3",  DTAPI_MOD_2_3},     // DVB-S, S2, T
        {u"2/5",  DTAPI_MOD_2_5},     // DVB-S2
        {u"3/4",  DTAPI_MOD_3_4},     // DVB-S, S2, T
        {u"3/5",  DTAPI_MOD_3_5},     // DVB-S2
        {u"4/5",  DTAPI_MOD_4_5},     // DVB-S, S2
        {u"5/6",  DTAPI_MOD_5_6},     // DVB-S, S2, T
        {u"6/7",  DTAPI_MOD_6_7},     // DVB-S, S2
        {u"7/8",  DTAPI_MOD_7_8},     // DVB-S, S2, T
        {u"8/9",  DTAPI_MOD_8_9},     // DVB-S2
        {u"9/10", DTAPI_MOD_9_10},    // DVB-S2
    });
    help(u"code-rate",
         u"For demodulators devices only: specify the code rate. "
         u"The specified value depends on the modulation type.\n"
         u"DVB-S: 1/2, 2/3, 3/4, 4/5, 5/6, 6/7, 7/8.\n"
         u"DVB-S2: 1/2, 1/3, 1/4, 2/3, 2/5, 3/4, 3/5, 4/5, 5/6, 6/7, 7/8, 8/9, 9/10.\n"
         u"DVB-T: 1/2, 2/3, 3/4, 5/6, 7/8.\n"
         u"The default is auto.");

    option(u"constellation", 0, Names {
        {u"auto",   DTAPI_MOD_DVBT_CO_AUTO},
        {u"QPSK",   DTAPI_MOD_DVBT_QPSK},
        {u"16-QAM", DTAPI_MOD_DVBT_QAM16},
        {u"64-QAM", DTAPI_MOD_DVBT_QAM64},
    });
    help(u"constellation",
         u"DVB-T demodulators: indicate the constellation type. The default is auto.");

    option(u"device", 'd', UNSIGNED);
    help(u"device",
         u"Device index, from 0 to N-1 (with N being the number of Dektec devices "
         u"in the system). Use the command \"tsdektec -a [-v]\" to have a "
         u"complete list of devices in the system. By default, use the first "
         u"input Dektec device.");

    option(u"serial", 0, UNSIGNED);
    help(u"serial",
         u"Serial number of the Dektec device to use, as displayed by \"tsdektec -a -v\" "
         u"or in the JSON output of \"tsdektec -a -j\". The options --device and --serial "
         u"are mutually exclusive. By default, use the first input Dektec device.");

    option(u"dvbt-bandwidth", 0, Names {
        {u"1.7", DTAPI_DVBT2_1_7MHZ},
        {u"5",   DTAPI_DVBT2_5MHZ},
        {u"6",   DTAPI_DVBT2_6MHZ},
        {u"7",   DTAPI_DVBT2_7MHZ},
        {u"8",   DTAPI_DVBT2_8MHZ},
        {u"10",  DTAPI_DVBT2_10MHZ},
    });
    help(u"dvbt-bandwidth",
         u"DVB-T/T2 demodulators: indicate the bandwidth in MHz. The default is 8 MHz. "
         u"The bandwidth values 1.7, 5 and 10 MHz are valid for DVB-T2 only.");

    option(u"fifo-size", 0, INTEGER, 0, 1, 1024, UNLIMITED_VALUE);
    help(u"fifo-size",
         u"Set the FIFO size in bytes of the input channel in the Dektec device. "
         u"The default value depends on the device type.");

    option(u"preload-fifo");
    help(u"preload-fifo",
         u"Wait for the reception FIFO (hardware buffer) to be half-full before starting reception.");

    option(u"frequency", 'f', POSITIVE);
    help(u"frequency",
         u"All demodulators: indicate the frequency, in Hz, of the input carrier. There is no default. "
         u"For DVB-S/S2 receivers, the specified frequency is the \"intermediate\" "
         u"frequency. For convenience, the option --satellite-frequency can be used "
         u"instead of --frequency when the intermediate frequency is unknown. "
         u"For DTA-2137 receivers, the valid range is 950 MHz to 2150 MHz (L Band).");

    option(u"guard-interval", 0, Names {
        {u"auto", DTAPI_MOD_DVBT_GU_AUTO},
        {u"1/32", DTAPI_MOD_DVBT_G_1_32},
        {u"1/16", DTAPI_MOD_DVBT_G_1_16},
        {u"1/8",  DTAPI_MOD_DVBT_G_1_8},
        {u"1/4",  DTAPI_MOD_DVBT_G_1_4},
    });
    help(u"guard-interval",
         u"DVB-T demodulators: indicate the guard interval. The default is auto.");

    option(u"isdbt-bandwidth", 0, Names {
        {u"5", DTAPI_ISDBT_BW_5MHZ},
        {u"6", DTAPI_ISDBT_BW_6MHZ},
        {u"7", DTAPI_ISDBT_BW_7MHZ},
        {u"8", DTAPI_ISDBT_BW_8MHZ},
    });
    help(u"isdbt-bandwidth",
         u"ISDB-T demodulators: indicate the bandwidth in MHz. The default is 8 MHz.");

    option(u"isdbt-segments", 0, Names {
        {u"1",  DTAPI_ISDBT_SEGM_1},
        {u"3",  DTAPI_ISDBT_SEGM_3},
        {u"13", DTAPI_ISDBT_SEGM_13},
    });
    help(u"isdbt-segments",
         u"ISDB-T demodulators: indicate the number of segments. The default is 1.");

    option(u"isdbt-subchannel", 0, INTEGER, 0, 1, 0, 41);
    help(u"isdbt-subchannel",
         u"ISDB-T demodulators: indicate the sub-channel number (0..41) of the centre segment of the spectrum. "
         u"The default is 22.");

    option(u"isi", 0, INTEGER, 0, 1, 0, 255);
    help(u"isi",
         u"DVB-S2 demodulators: select the Input Stream Id (ISI) of the multistream to demodulate, "
         u"from 0 to 255. Without this option, the input stream selection of the device is left unchanged. "
         u"This option has no effect on single-stream carriers or non-DVB-S2 modulations.");

    option(u"j83", 0, Names {
        {u"A", DTAPI_MOD_J83_A},
        {u"B", DTAPI_MOD_J83_B},
        {u"C", DTAPI_MOD_J83_C},
    });
    help(u"j83",
         u"QAM demodulators: indicate the ITU-T J.83 annex to use. "
         u"A is DVB-C, B is American QAM, C is Japanese QAM. The default is A.");

    option(u"lnb", 0, STRING);
    help(u"lnb",
         u"DVB-S/S2 receivers: description of the LNB which is used to convert the "
         u"--satellite-frequency into an intermediate frequency. This option is "
         u"useless when --satellite-frequency is not specified. "
         u"The specified string is the name (or an alias for that name) "
         u"of a preconfigured LNB in the configuration file tsduck.lnbs.xml. "
         u"For compatibility, the legacy format 'low_freq[,high_freq,switch_freq]' is also accepted "
         u"(all frequencies are in MHz). The default is a universal extended LNB.");

    option(u"modulation", 'm', Names {
        {u"ATSC-VSB",      DTAPI_MOD_ATSC},
        {u"DAB",           DTAPI_MOD_DAB},
        {u"DVB-C2",        DTAPI_MOD_DVBC2},
        {u"DVB-S",         DTAPI_MOD_DVBS_QPSK},
        {u"DVB-S-QPSK",    DTAPI_MOD_DVBS_QPSK},
        {u"DVB-S2-8PSK",   DTAPI_MOD_DVBS2_8PSK},
        {u"DVB-S2-16APSK", DTAPI_MOD_DVBS2_16APSK},
        {u"DVB-S2-32APSK", DTAPI_MOD_DVBS2_32APSK},
        {u"DVB-S2",        DTAPI_MOD_DVBS2_QPSK},
        {u"DVB-S2-QPSK",   DTAPI_MOD_DVBS2_QPSK},
        {u"DVB-T",         DTAPI_MOD_DVBT},
        {u"DVB-T2",        DTAPI_MOD_DVBT2},
        {u"ISDB-T",        DTAPI_MOD_ISDBT},
        {u"16-QAM",        DTAPI_MOD_QAM16},
        {u"32-QAM",        DTAPI_MOD_QAM32},
        {u"64-QAM",        DTAPI_MOD_QAM64},
        {u"128-QAM",       DTAPI_MOD_QAM128},
        {u"256-QAM",       DTAPI_MOD_QAM256},
        {u"QAM",           DTAPI_MOD_QAM_AUTO},
    });
    help(u"modulation",
         u"For demodulators, indicate the modulation type. "
         u"The supported modulation types depend on the device model. "
         u"The default modulation type is DVB-S.\n");

    option(u"no-lnb-control");
    help(u"no-lnb-control",
         u"DVB-S/S2 receivers: do not send any control command to the LNB.");

    option(u"pls-code", 0, INTEGER, 0, 1, 0, PLS_CODE_MAX);
    help(u"pls-code",
         u"DVB-S2 demodulators: specify the Physical Layer Scrambling (PLS) code value, from 0 to 262143, "
         u"in GOLD or ROOT mode depending on --pls-mode. The default is 0 (GOLD), the standard scrambling "
         u"sequence. Other values require Dektec SDK 2026.09 or higher (drivers, DTAPI 6.14 and "
         u"DtapiService) and a device which supports them, such as DTA-2127, DTA-2128 or DTA-2132.");

    option(u"pls-mode", 0, PLSModeEnum());
    help(u"pls-mode", u"mode",
         u"DVB-S2 demodulators: specify the Physical Layer Scrambling (PLS) mode of --pls-code. "
         u"The default is GOLD.");

    option(u"polarity", 0, PolarizationEnum());
    help(u"polarity",
         u"DVB-S/S2 receivers: indicate the polarity. The default is \"vertical\".");

    option(u"qam-b", 0, Names {
        {u"auto",     DTAPI_MOD_QAMB_IL_AUTO},
        {u"I128-J1D", DTAPI_MOD_QAMB_I128_J1D},
        {u"I64-J2",   DTAPI_MOD_QAMB_I64_J2},
        {u"I32-J4",   DTAPI_MOD_QAMB_I32_J4},
        {u"I16-J8",   DTAPI_MOD_QAMB_I16_J8},
        {u"I8-J16",   DTAPI_MOD_QAMB_I8_J16},
        {u"I128-J1",  DTAPI_MOD_QAMB_I128_J1},
        {u"I128-J2",  DTAPI_MOD_QAMB_I128_J2},
        {u"I128-J3",  DTAPI_MOD_QAMB_I128_J3},
        {u"I128-J4",  DTAPI_MOD_QAMB_I128_J4},
        {u"I128-J5",  DTAPI_MOD_QAMB_I128_J5},
        {u"I128-J6",  DTAPI_MOD_QAMB_I128_J6},
        {u"I128-J7",  DTAPI_MOD_QAMB_I128_J7},
        {u"I128-J8",  DTAPI_MOD_QAMB_I128_J8},
    });
    help(u"qam-b",
         u"QAM demodulators: with --j83 B, indicate the QAM-B interleaver mode. "
         u"The default is auto.");

    option(u"receive-timeout", 't', UNSIGNED);
    help(u"receive-timeout",
         u"Specify the data reception timeout in milliseconds. "
         u"This timeout applies to each receive operation, individually. "
         u"A zero timeout means non-blocking reception. "
         u"By default, receive operations wait for data, possibly forever.");

    option(u"satellite-frequency", 0, POSITIVE);
    help(u"satellite-frequency",
         u"DVB-S/S2 receivers: indicate the target satellite frequency, in Hz, of "
         u"the input carrier. The actual frequency at the input of the receiver "
         u"is the \"intermediate\" frequency which is computed based on the "
         u"characteristics of the LNB (see option --lnb). This option is useful "
         u"when the satellite frequency is better known than the intermediate "
         u"frequency. The options --frequency and --satellite-frequency are mutually "
         u"exclusive.");

    option(u"satellite-number", 0, INTEGER, 0, 1, 0, 3);
    help(u"satellite-number",
         u"DVB-S/S2 receivers: indicate the satellite/dish number. "
         u"Must be 0 to 3 with DiSEqC switches and 0 to 1 for non-DiSEqC switches. "
         u"The default is 0.");

    option(u"symbol-rate", 0, POSITIVE);
    help(u"symbol-rate",
         u"DVB-C/S/S2 demodulators: Specify the symbol rate in symbols/second. "
         u"By default, automatically detect the symbol rate.");

    option(u"t2-profile", 0, Names {
        {u"base", DTAPI_DVBT2_PROFILE_BASE},
        {u"lite", DTAPI_DVBT2_PROFILE_LITE},
    });
    help(u"t2-profile",
         u"DVB-T2 demodulators: indicate the DVB-T2 profile. The default is base.");

    option(u"transmission-mode", 0, Names {
        {u"auto", DTAPI_MOD_DVBT_MD_AUTO},
        {u"2K",   DTAPI_MOD_DVBT_2K},
        {u"8K",   DTAPI_MOD_DVBT_8K},
    });
    help(u"transmission-mode",
         u"DVB-T demodulators: indicate the transmission mode. The default is auto.");

    option(u"vsb", 0, Names {
        {u"8",  DTAPI_MOD_ATSC_VSB8},
        {u"16", DTAPI_MOD_ATSC_VSB16},
    });
    help(u"vsb",
         u"ATSC demodulators: indicate the VSB constellation. The default is 8.");
}


//----------------------------------------------------------------------------
// Input destructor
//----------------------------------------------------------------------------

ts::DektecInputPlugin::~DektecInputPlugin()
{
    DektecInputPlugin::stop();
}


//----------------------------------------------------------------------------
// Command line options method
//----------------------------------------------------------------------------

bool ts::DektecInputPlugin::getOptions()
{
    getIntValue(_guts->dev_index, u"device", -1);
    getIntValue(_guts->serial, u"serial", -1);
    getIntValue(_guts->chan_index, u"channel", -1);
    getIntValue(_guts->timeout_ms, u"receive-timeout", _guts->timeout_ms); // preserve previous value
    getIntValue(_guts->sat_number, u"satellite-number", 0);
    getOptionalIntValue(_guts->isi, u"isi", true);
    getIntValue(_guts->polarity, u"polarity", POL_VERTICAL);
    getIntValue(_guts->opt_fifo_size, u"fifo-size", 0);
    _guts->preload_fifo = present(u"preload-fifo");
    _guts->high_band = false;
    _guts->lnb_setup = false;
    _guts->is_dvbs2 = false;

    bool success = GetDektecIOStandardArgs(*this, _guts->iostd_value, _guts->iostd_subvalue) &&
                   GetDektecIPArgs(*this, true, _guts->ip_pars);

    if (present(u"device") && present(u"serial")) {
        error(u"options --device and --serial are mutually exclusive");
        success = false;
    }

    // Compute carrier frequency
    if (present(u"frequency") && present(u"satellite-frequency")) {
        error(u"options --frequency and --satellite-frequency are mutually exclusive");
        success = false;
    }
    uint64_t sat_frequency = intValue<uint64_t>(u"satellite-frequency", 0);
    if (sat_frequency > 0) {
        // Get LNB description.
        const LNB lnb(value(u"lnb"), *tsp);
        LNB::Transposition transposition;
        if (!lnb.isValid() || !lnb.transpose(transposition, sat_frequency, _guts->polarity, *tsp)) {
            error(u"invalid LNB / satellite frequency");
            success = false;
        }
        _guts->demod_freq = transposition.intermediate_frequency;
        _guts->high_band = transposition.band_index > 0;
    }
    else {
        _guts->demod_freq = intValue<uint64_t>(u"frequency", 0);
    }

    // Demodulation parameters.
    if (_guts->demod_freq > 0) {

        Dtapi::DTAPI_RESULT status = _guts->demod_pars.SetModType(intValue<int>(u"modulation", DTAPI_MOD_DVBS_QPSK));
        if (status != DTAPI_OK) {
            error(u"error setting modulation type: %s", DektecStrError(status));
            success = false;
        }

        bool mod_ok = true;
        switch (_guts->demod_pars.GetModType()) {
            case DTAPI_MOD_ATSC: {
                Dtapi::DtDemodParsAtsc* atsc = _guts->demod_pars.Atsc();
                mod_ok = atsc != nullptr;
                if (mod_ok) {
                    atsc->m_Constellation = intValue<int>(u"vsb", DTAPI_MOD_ATSC_VSB8);
                }
                break;
            }
            case DTAPI_MOD_DAB: {
                // There is no parameter for DAB in Dektec demodulators (empty structure).
                Dtapi::DtDemodParsDab* dab = _guts->demod_pars.Dab();
                mod_ok = dab != nullptr;
                break;
            }
            case DTAPI_MOD_DVBC2: {
                Dtapi::DtDemodParsDvbC2* dvbc2 = _guts->demod_pars.DvbC2();
                mod_ok = dvbc2 != nullptr;
                if (mod_ok) {
                    dvbc2->m_Bandwidth = intValue<int>(u"c2-bandwidth", DTAPI_DVBC2_8MHZ);
                    dvbc2->m_ScanL1Part2Data = false;
                }
                break;
            }
            case DTAPI_MOD_DVBS_QPSK: {
                Dtapi::DtDemodParsDvbS* dvbs = _guts->demod_pars.DvbS();
                mod_ok = dvbs != nullptr;
                if (mod_ok) {
                    dvbs->m_CodeRate = intValue<int>(u"code-rate", DTAPI_MOD_CR_AUTO);
                    dvbs->m_SymRate = intValue<int>(u"symbol-rate", DTAPI_MOD_SYMRATE_AUTO);
                    dvbs->m_SpecInv = DTAPI_MOD_S_S2_SPECINV_AUTO;
                }
                _guts->lnb_setup = true;
                break;
            }
            case DTAPI_MOD_DVBS2_8PSK:
            case DTAPI_MOD_DVBS2_16APSK:
            case DTAPI_MOD_DVBS2_32APSK:
            case DTAPI_MOD_DVBS2_QPSK: {
                Dtapi::DtDemodParsDvbS2* dvbs2 = _guts->demod_pars.DvbS2();
                mod_ok = dvbs2 != nullptr;
                if (mod_ok) {
                    dvbs2->m_CodeRate = intValue<int>(u"code-rate", DTAPI_MOD_CR_AUTO);
                    dvbs2->m_SymRate = intValue<int>(u"symbol-rate", DTAPI_MOD_SYMRATE_AUTO);
                    dvbs2->m_FecFrame = DTAPI_MOD_S2_FRM_AUTO;
                    dvbs2->m_Pilots = DTAPI_MOD_S2_PILOTS_AUTO;
                    dvbs2->m_SpecInv = DTAPI_MOD_S_S2_SPECINV_AUTO;

                    // DTAPI expects the PLS code as a GOLD sequence index.
                    const uint32_t pls_code = intValue<uint32_t>(u"pls-code", 0);
                    uint32_t gold_code = pls_code;
                    if (intValue<PLSMode>(u"pls-mode", PLS_GOLD) == PLS_ROOT) {
                        gold_code = PLSCodeRootToGold(pls_code);
                        if (!present(u"pls-code")) {
                            error(u"--pls-code is required with --pls-mode ROOT");
                            success = false;
                        }
                        else if (gold_code > PLS_CODE_MAX) {
                            error(u"invalid ROOT PLS code %d", pls_code);
                            success = false;
                        }
                    }
#if TS_DTAPI_VERSION >= 614
                    dvbs2->m_ScramblingSeqNr = int(gold_code);
#else
                    if (gold_code != 0) {
                        error(u"PLS code requires DTAPI 6.14 or higher");
                        success = false;
                    }
#endif
                }
                _guts->is_dvbs2 = true;
                _guts->lnb_setup = true;
                break;
            }
            case DTAPI_MOD_DVBT: {
                Dtapi::DtDemodParsDvbT* dvbt = _guts->demod_pars.DvbT();
                mod_ok = dvbt != nullptr;
                if (mod_ok) {
                    dvbt->m_Bandwidth = intValue<int>(u"dvbt-bandwidth", DTAPI_MOD_DVBT_8MHZ);
                    dvbt->m_CodeRate = intValue<int>(u"code-rate", DTAPI_MOD_CR_AUTO);
                    dvbt->m_Constellation = intValue<int>(u"constellation", DTAPI_MOD_DVBT_CO_AUTO);
                    dvbt->m_Guard = intValue<int>(u"guard-interval", DTAPI_MOD_DVBT_GU_AUTO);
                    dvbt->m_Mode = intValue<int>(u"transmission-mode", DTAPI_MOD_DVBT_MD_AUTO);
                    dvbt->m_Interleaving = DTAPI_MOD_DVBT_IL_AUTO;
                }
                break;
            }
            case DTAPI_MOD_DVBT2: {
                Dtapi::DtDemodParsDvbT2* dvbt2 = _guts->demod_pars.DvbT2();
                mod_ok = dvbt2 != nullptr;
                if (mod_ok) {
                    dvbt2->m_Bandwidth = intValue<int>(u"dvbt-bandwidth", DTAPI_DVBT2_8MHZ);
                    dvbt2->m_T2Profile = intValue<int>(u"t2-profile", DTAPI_DVBT2_PROFILE_BASE);
                }
                break;
            }
            case DTAPI_MOD_ISDBT: {
                Dtapi::DtDemodParsIsdbt* isdbt = _guts->demod_pars.Isdbt();
                mod_ok = isdbt != nullptr;
                if (mod_ok) {
                    isdbt->m_Bandwidth = intValue<int>(u"isdbt-bandwidth", DTAPI_ISDBT_BW_8MHZ);
                    isdbt->m_SubChannel = intValue<int>(u"isdbt-subchannel", 22); // 0..41, channel 22 is the default
                    isdbt->m_NumberOfSegments = intValue<int>(u"isdbt-segments", DTAPI_ISDBT_SEGM_1);
                }
                break;
            }
            case DTAPI_MOD_QAM16:
            case DTAPI_MOD_QAM32:
            case DTAPI_MOD_QAM64:
            case DTAPI_MOD_QAM128:
            case DTAPI_MOD_QAM256:
            case DTAPI_MOD_QAM_AUTO: {
                Dtapi::DtDemodParsQam* qam = _guts->demod_pars.Qam();
                mod_ok = qam != nullptr;
                if (mod_ok) {
                    qam->m_SymRate = intValue<int>(u"symbol-rate", DTAPI_MOD_SYMRATE_AUTO);
                    qam->m_Annex = intValue<int>(u"j83", DTAPI_MOD_J83_A);
                    qam->m_Interleaving = intValue<int>(u"qam-b", DTAPI_MOD_QAMB_IL_AUTO);
                }
                break;
            }
            default: {
                error(u"invalid Dektec demodulation type");
                success = false;
                break;
            }
        }

        // Check if any parameter structure was inaccessible.
        if (!mod_ok) {
            error(u"internal Dektec library error, no parameter for modulation type");
            success = false;
        }

        // Check consistency of demodulation parameters.
        debug(u"Dektec demodulation parameters: %s", demodParsToXml());
        status = _guts->demod_pars.CheckValidity();
        if (status != DTAPI_OK) {
            error(u"invalid Dektec demodulation parameters: %s", DektecStrError(status));
            success = false;
        }
    }

    // Multistream and PLS options apply to DVB-S2 only.
    if (!_guts->is_dvbs2 && (present(u"isi") || present(u"pls-code") || present(u"pls-mode"))) {
        warning(u"--isi, --pls-code and --pls-mode ignored: they only apply to DVB-S2 demodulation");
    }

    // Skip LNB setup if no-lnb-control option is present
    if (present(u"no-lnb-control")) {
        _guts->lnb_setup = false;
    }

    return success;
}


//----------------------------------------------------------------------------
// Get the demodulation options as an XML string (debug mode only).
//----------------------------------------------------------------------------

ts::UString ts::DektecInputPlugin::demodParsToXml()
{
    UString uxml;
    if (debug()) {
        std::wstring wxml;
        Dtapi::DTAPI_RESULT status = _guts->demod_pars.ToXml(wxml);
        if (status != DTAPI_OK && wxml.empty()) {
            uxml = u"invalid demod pars: " + DektecStrError(status);
        }
        else {
            uxml.assignFromWChar(wxml);
        }
        uxml.trim();
    }
    return uxml;
}


//----------------------------------------------------------------------------
// Set receive timeout from tsp.
//----------------------------------------------------------------------------

bool ts::DektecInputPlugin::setReceiveTimeout(cn::milliseconds timeout)
{
    if (timeout.count() > 0) {
        _guts->timeout_ms = int(timeout.count());
    }
    return true;
}


//----------------------------------------------------------------------------
// Input start method
//----------------------------------------------------------------------------

bool ts::DektecInputPlugin::start()
{
    if (_guts->is_started) {
        error(u"already started");
        return false;
    }

    // Locate the device
    if (!_guts->device.getDevice(_guts->dev_index, _guts->chan_index, true, _guts->serial, *tsp)) {
        return false;
    }

    // Open the device
    debug(u"attaching to device %s serial 0x%X", _guts->device.model, _guts->device.desc.m_Serial);
    Dtapi::DTAPI_RESULT status = _guts->dtdev.AttachToSerial(_guts->device.desc.m_Serial);
    if (status != DTAPI_OK) {
        error(u"error attaching input Dektec device %d: %s", _guts->dev_index, DektecStrError(status));
        return false;
    }

    // Determine port number and channel capabilities.
    const int port = _guts->device.input[_guts->chan_index].m_Port;
    Dtapi::DtCaps dt_flags = _guts->device.input[_guts->chan_index].m_Flags;

    // Open the input channel.
    debug(u"attaching to port %d", port);
    status = _guts->chan.AttachToPort(&_guts->dtdev, port);
    if (status != DTAPI_OK) {
        error(u"error attaching input channel %d of Dektec device %d: %s", _guts->chan_index, _guts->dev_index, DektecStrError(status));
        _guts->dtdev.Detach();
        return false;
    }

    // Reset input channel
    debug(u"resetting channel, mode: %d", DTAPI_FULL_RESET);
    status = _guts->chan.Reset(DTAPI_FULL_RESET);
    if (status != DTAPI_OK) {
        return startError(u"input device reset error", status);
    }

    debug(u"setting RxControl, mode: %d", DTAPI_RXCTRL_IDLE);
    status = _guts->chan.SetRxControl(DTAPI_RXCTRL_IDLE);
    if (status != DTAPI_OK) {
        return startError(u"device SetRxControl error", status);
    }

    debug(u"clearing FIFO and flags");
    _guts->chan.ClearFifo();            // Clear FIFO (i.e. start with zero load)
    _guts->chan.ClearFlags(0xFFFFFFFF); // Clear all flags

    // Get max FIFO size.
    _guts->max_fifo_size = 0;
    debug(u"getting FIFO max size");
    status = _guts->chan.GetMaxFifoSize(_guts->max_fifo_size);
    if (status != DTAPI_OK || _guts->max_fifo_size == 0) {
        // Not supported on this device, use hard-coded value.
        _guts->max_fifo_size = int(DTA_FIFO_SIZE);
        debug(u"retrieving max FIFO size is not supported");
    }
    debug(u"max FIFO size: %'d bytes", _guts->max_fifo_size);

    // Get/set actual FIFO size.
    _guts->cur_fifo_size = _guts->max_fifo_size;
    if (_guts->opt_fifo_size > 0) {
        debug(u"setting FIFO size to %'d", _guts->opt_fifo_size);
        status = _guts->chan.SetFifoSize(_guts->opt_fifo_size);
        if (status == DTAPI_OK) {
            _guts->cur_fifo_size = _guts->opt_fifo_size;
        }
        else {
            error(u"error setting FIFO size: %s", DektecStrError(status));
        }
    }
    debug(u"using FIFO size: %'d bytes", _guts->cur_fifo_size);

    // Configure I/O standard if necessary.
    if (_guts->iostd_value >= 0) {
        debug(u"setting IO config of port %d, group: %d, value: %d, subvalue: %d", port, DTAPI_IOCONFIG_IOSTD, _guts->iostd_value, _guts->iostd_subvalue);
        status = _guts->chan.SetIoConfig(DTAPI_IOCONFIG_IOSTD, _guts->iostd_value, _guts->iostd_subvalue);
        if (status != DTAPI_OK) {
            return startError(u"error setting I/O standard", status);
        }
    }

    // Apply demodulation settings.
    if (_guts->demod_freq > 0) {

        // Configure the LNB for satellite reception, only if input channel supports it.
        if (_guts->lnb_setup) {
            if ((dt_flags & DTAPI_CAP_LNB) == 0) {
                verbose(u"input channel does not support LNB control, skipping it");
            }
            else if (!configureLNB()) {
                return false;
            }
        }
        else if ((dt_flags & DTAPI_CAP_LNB) != 0) {
            // If channel has LNB capability but lnb_setup is false, we force LNB disabling
            debug(u"disabling LNB control");
            status = _guts->chan.LnbEnable(false);
            if (status != DTAPI_OK) {
                return startError(u"error disabling LNB control", status);
            }
        }

        // Tune to the frequency and demodulation parameters.
        debug(u"tuning to frequency %'d Hz, demod: %s", _guts->demod_freq, demodParsToXml());
        status = _guts->chan.Tune(int64_t(_guts->demod_freq), &_guts->demod_pars);
        if (status != DTAPI_OK) {
            return startError(u"error tuning Dektec demodulator", status);
        }

        // Select the DVB-S2 input stream (ISI), only with --isi. Ignored by the device on
        // single-stream carriers. If the --isi value does not exist on the carrier, no stream is received.
        if (_guts->is_dvbs2 && _guts->isi.has_value()) {
            if ((dt_flags & DTAPI_CAP_RX_DVBS2_MIS) == 0) {
                warning(u"--isi ignored: this device does not support DVB-S2 multistream");
            }
            else {
                Dtapi::DtDvbS2StreamSelPars sel;
                sel.m_Isi = _guts->isi.value();
                debug(u"selecting DVB-S2 ISI %d", sel.m_Isi);
                status = _guts->chan.SetStreamSelection(sel);
                if (status != DTAPI_OK) {
                    return startError(u"error selecting DVB-S2 input stream (ISI)", status);
                }
            }
        }
    }

    // Set IP parameters for TS-over-IP.
    if ((dt_flags & DTAPI_CAP_IP) != 0) {
        if (!CheckDektecIPArgs(true, _guts->ip_pars, *tsp)) {
            return startError(u"invalid TS-over-IP parameters", DTAPI_OK);
        }

        // Report actual parameters in debug mode
        debug(u"setting IP parameters: DtIpPars2 = {");
        DektecDevice::ReportIpPars(_guts->ip_pars, *tsp, Severity::Debug, u"  ");
        debug(u"}");

        // For unicast the IP address is actually a don't care, but the DTAPI
        // only accepts 0.0.0.0 or the board own IP address => Check for unicast
        // IP address and set it to 0.0.0.0, so that DTAPI always accepts it.
        const bool ipv6 = (_guts->ip_pars.m_Flags & DTAPI_IP_V6) != 0;
        clearIfUnicast(_guts->ip_pars.m_Ip, sizeof(_guts->ip_pars.m_Ip), ipv6);
        clearIfUnicast(_guts->ip_pars.m_Ip2, sizeof(_guts->ip_pars.m_Ip2), ipv6);

        status = _guts->chan.SetIpPars(&_guts->ip_pars);
        if (status != DTAPI_OK) {
            return startError(u"output device SetIpPars error", status);
        }
    }

    // Set the receiving packet size to 188 bytes (the size of the packets
    // which are returned by the board to the application, dropping extra 16
    // bytes if the transmitted packets are 204-byte).
    debug(u"setting RxMode, mode: %d", DTAPI_RXMODE_ST188);
    status = _guts->chan.SetRxMode(DTAPI_RXMODE_ST188);
    if (status != DTAPI_OK) {
        return startError(u"device SetRxMode error", status);
    }

    // Start the capture on the input device (set receive control to "receive")
    debug(u"setting RxControl, mode: %d", DTAPI_RXCTRL_RCV);
    status = _guts->chan.SetRxControl(DTAPI_RXCTRL_RCV);
    if (status != DTAPI_OK) {
        return startError(u"device SetRxControl error", status);
    }

    // Count number of receive() operations in "initialization" phase.
    _guts->init_cnt = INIT_RECEIVE_COUNT;
    _guts->is_started = true;
    return true;
}


//----------------------------------------------------------------------------
// Clear an IP address in a Dtapi::DtIpPars2 if this is a unicast address.
//----------------------------------------------------------------------------

void ts::DektecInputPlugin::clearIfUnicast(unsigned char* ip, size_t ip_size, bool ipv6)
{
    const bool is_multicast =
        (!ipv6 && ip_size >= 4 && ip[0] >= 224 && ip[0] <= 239) ||
        (ipv6 && ip_size >= 16 && ip[0] == 0xFF);
    if (!is_multicast) {
        // Not in the multicast range => must be unicast => clear the IP address.
        MemZero(ip, ip_size);
    }
}


//----------------------------------------------------------------------------
// Output start error method
//----------------------------------------------------------------------------

bool ts::DektecInputPlugin::startError(const UString& message, unsigned int status)
{
    if (status == DTAPI_OK) {
        error(message);
    }
    else {
        error(u"%s: %s", message, DektecStrError(status));
    }
    _guts->chan.Detach(0);
    _guts->dtdev.Detach();
    return false;
}


//----------------------------------------------------------------------------
// Configure the LNB.
//----------------------------------------------------------------------------

bool ts::DektecInputPlugin::configureLNB()
{
    // For satellite reception, control the dish first.
    // See the LinuxTV implementation for more details (file linux/tsTuner.cpp).
    //
    // Modern LNB's switch their polarisation depending of the DC component of
    // their input (13V for vertical polarisation, 18V for horizontal).
    // When they see a 22kHz signal at their input they switch into the high
    // band and use a somewhat higher intermediate frequency to downconvert
    // the signal.
    //
    // When your satellite equipment contains a DiSEqC switch device to switch
    // between different satellites you have to send the according DiSEqC
    // commands, usually command 0x38. Take a look into the DiSEqC spec
    // available at http://www.eutelsat.org/ for the complete list of commands.
    //
    // The burst signal is used in old equipments and by cheap satellite A/B
    // switches.
    //
    // Voltage, burst and 22kHz tone have to be consistent to the values
    // encoded in the DiSEqC commands.

    // Enable the LNB controller.
    Dtapi::DTAPI_RESULT status = _guts->chan.LnbEnable(true);
    if (status != DTAPI_OK) {
        return startError(u"error enabling Dektec LNB controller", status);
    }

    // Stop 22 kHz continuous tone (was on if previously tuned on high band).
    status = _guts->chan.LnbEnableTone(false);
    if (status != DTAPI_OK) {
        return startError(u"error stopping LNB tone", status);
    }

    // Setup polarisation voltage: 13V for vertical polarisation, 18V for horizontal
    status = _guts->chan.LnbSetVoltage(_guts->polarity == POL_VERTICAL ? DTAPI_LNB_13V : DTAPI_LNB_18V);
    if (status != DTAPI_OK) {
        return startError(u"error setting LNB voltage", status);
    }

    // Wait at least 15ms. Not sure it is necessary with Dektec. It is necessary with LinuxTV.
    // Is this required by Linux TV or this is the required LNB setup ?
    std::this_thread::sleep_for(cn::milliseconds(15));

    // Send tone burst: A for satellite 0, B for satellite 1.
    // DiSEqC switches may address up to 4 dishes (satellite number 0 to 3)
    // while non-DiSEqC switches can address only 2 (satellite number 0 to 1).
    // This is why the DiSEqC command has space for 2 bits (4 states) while
    // the "send tone burst" command is binary (A or B).
    status = _guts->chan.LnbSendBurst(_guts->sat_number == 0 ? DTAPI_LNB_BURST_A : DTAPI_LNB_BURST_B);
    if (status != DTAPI_OK) {
        return startError(u"error sending LNB burst", status);
    }

    // Wait 15ms again.
    std::this_thread::sleep_for(cn::milliseconds(15));

    // Send DiSEqC commands. See DiSEqC spec ...
    uint8_t cmd[6];
    cmd[0] = 0xE0;  // Command from master, no reply expected, first transmission
    cmd[1] = 0x10;  // Any LNB or switcher (master to all)
    cmd[2] = 0x38;  // Write to port group 0
    cmd[3] = 0xF0 | // Clear all 4 flags first, then set according to next 4 bits
        ((uint8_t(_guts->sat_number) << 2) & 0x0F) |
        (_guts->polarity == POL_VERTICAL ? 0x00 : 0x02) |
        (_guts->high_band ? 0x01 : 0x00);
    cmd[4] = 0x00;  // Unused
    cmd[5] = 0x00;  // Unused

    status = _guts->chan.LnbSendDiseqcMessage(cmd, int(sizeof(cmd)));
    if (status != DTAPI_OK) {
        return startError(u"error sending DiSeqC command", status);
    }

    // Wait 15ms again.
    std::this_thread::sleep_for(cn::milliseconds(15));

    // Start the 22kHz continuous tone when tuning to a transponder in the high band
    status = _guts->chan.LnbEnableTone(_guts->high_band);
    if (status != DTAPI_OK) {
        return startError(u"error set LNB tone", status);
    }

    return true;
}


//----------------------------------------------------------------------------
// Input stop method
//----------------------------------------------------------------------------

bool ts::DektecInputPlugin::stop()
{
    if (_guts->is_started) {
        _guts->chan.Detach(0);
        _guts->dtdev.Detach();
        _guts->is_started = false;
    }
    return true;
}


//----------------------------------------------------------------------------
// Get input bitrate
//----------------------------------------------------------------------------

ts::BitRate ts::DektecInputPlugin::getBitrate()
{
    if (!_guts->is_started) {
        return 0;
    }

    int bitrate = 0;
    Dtapi::DTAPI_RESULT status = _guts->chan.GetTsRateBps(bitrate);

    if (status != DTAPI_OK) {
        error(u"error getting Dektec device input bitrate: %s", DektecStrError(status));
        return 0;
    }
    if (_guts->got_bitrate && bitrate != _guts->cur_bitrate) {
        verbose(u"new input bitrate: %'d b/s", bitrate);
    }

    _guts->got_bitrate = true;
    return _guts->cur_bitrate = bitrate;
}

ts::BitRateConfidence ts::DektecInputPlugin::getBitrateConfidence()
{
    // The returned bitrate is based on the Dektec device hardware.
    return BitRateConfidence::HARDWARE;
}


//----------------------------------------------------------------------------
// Input method
//----------------------------------------------------------------------------

size_t ts::DektecInputPlugin::receive(TSPacket* buffer, TSPacketMetadata* pkt_data, size_t max_packets)
{
    if (!_guts->is_started) {
        return 0;
    }

    Dtapi::DTAPI_RESULT status = DTAPI_OK;

    // If --preload-fifo is specified, wait for a half-full FIFO at the first receive().
    if (_guts->init_cnt == INIT_RECEIVE_COUNT && _guts->preload_fifo) {
        int fifo_load = 0;
        while ((status = _guts->chan.GetFifoLoad(fifo_load)) == DTAPI_OK && fifo_load < _guts->cur_fifo_size / 2) {
            std::this_thread::sleep_for(cn::milliseconds(10));
        }
        if (status != DTAPI_OK) {
            error(u"error getting input initial FIFO load: %s", DektecStrError(status));
        }
        else {
            debug(u"initial FIFO load: %'d bytes", fifo_load);
        }
    }

    // Count "initial" receive operations.
    if (_guts->init_cnt > 0) {
        _guts->init_cnt--;
    }

    int fifo_load = 0;
    status = _guts->chan.GetFifoLoad(fifo_load);
    if (status != DTAPI_OK) {
        error(u"error getting input FIFO load: %s", DektecStrError(status));
    }

    // After initialization, we check the receive FIFO load before reading it.
    if (_guts->init_cnt == 0 && fifo_load >= _guts->cur_fifo_size) {
        warning(u"input FIFO full, possible packet loss");
    }

    // For ASI inputs, the DekTec library expects to read multiples of 4 bytes only
    // If size is not a multiple of 4, an DTAPI_E_INVALID_SIZE will be thrown.
    // (This limitation does not apply for ASI over IP inputs)
    //
    // The TSDuck library expects whole PKT_SIZE packets (which we get because
    // mode DTAPI_RXMODE_ST188), else we will get an sync error.
    // Make sure we only read PKT_SIZE chunks.
    fifo_load = (fifo_load / PKT_SIZE) * PKT_SIZE;

    // If no data is available, wait for at least 1 packet
    int size = (fifo_load == 0) ? PKT_SIZE : fifo_load;

    // Do not read more than buffer can hold
    size = std::min(size, int(max_packets * PKT_SIZE));

    // Receive packets.
    if (_guts->timeout_ms < 0) {
        // Receive without timeout (wait forever if no input signal).
        status = _guts->chan.Read(reinterpret_cast<char*>(buffer), size, -1);
    }
    else {
        // Receive with timeout (can be null, ie. non-blocking).
        status = _guts->chan.Read(reinterpret_cast<char*>(buffer), size, _guts->timeout_ms);
    }

    if (status == DTAPI_OK) {
        return size / PKT_SIZE;
    }
    else {
        error(u"capture error on Dektec device %d: %s", _guts->dev_index, DektecStrError(status));
        return 0;
    }
}

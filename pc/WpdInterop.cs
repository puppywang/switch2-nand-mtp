using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;

namespace NandMtpPull
{
    [StructLayout(LayoutKind.Sequential)]
    public struct PROPERTYKEY
    {
        public Guid fmtid;
        public uint pid;
        public PROPERTYKEY(Guid g, uint p) { fmtid = g; pid = p; }
    }

    [StructLayout(LayoutKind.Explicit, Size = 24)]
    public struct PROPVARIANT
    {
        [FieldOffset(0)] public ushort vt;
        [FieldOffset(8)] public uint ulVal;
        [FieldOffset(8)] public ulong uhVal;
        [FieldOffset(8)] public IntPtr ptr;

        public const ushort VT_UI4 = 19;
        public static PROPVARIANT FromUInt32(uint v)
        {
            PROPVARIANT pv = new PROPVARIANT();
            pv.vt = VT_UI4;
            pv.ulVal = v;
            return pv;
        }
    }

    public static class WpdGuids
    {
        // CLSIDs (verified from Windows SDK 10.0.26100.0)
        public static readonly Guid CLSID_PortableDeviceManager = new Guid("0af10cec-2ecd-4b92-9581-34f6ae0637f3");
        public static readonly Guid CLSID_PortableDevice = new Guid("728a21c5-3d9e-48d7-9810-864848f0f404");
        public static readonly Guid CLSID_PortableDeviceValues = new Guid("0c15d503-d017-47ce-9016-7b3f978721cc");
        public static readonly Guid CLSID_PortableDeviceKeyCollection = new Guid("de2d022d-2480-43be-97f0-d1fa2cf98f4f");
        public static readonly Guid CLSID_PortableDevicePropVariantCollection = new Guid("08a99e2f-6d6d-4b80-af5a-baf2bcbe4cb9");

        // Content & functional categories
        public static readonly Guid WPD_CONTENT_TYPE_FOLDER = new Guid("27E2E392-A111-48E0-AB0C-E17705A05F85");
        public static readonly Guid WPD_CONTENT_TYPE_FUNCTIONAL_OBJECT = new Guid("99ED0160-17FF-4C44-9D98-1D7A6F941921");
        public static readonly Guid WPD_FUNCTIONAL_CATEGORY_STORAGE = new Guid("23F05BBC-15DE-4C2A-A55B-A9AF5CE412EF");

        // Common command properties
        private static readonly Guid CAT_COMMON = new Guid("F0422A9C-5DC8-4440-B5BD-5DF28835658A");
        public static readonly PROPERTYKEY WPD_PROPERTY_COMMON_COMMAND_CATEGORY = new PROPERTYKEY(CAT_COMMON, 1001);
        public static readonly PROPERTYKEY WPD_PROPERTY_COMMON_COMMAND_ID = new PROPERTYKEY(CAT_COMMON, 1002);
        public static readonly PROPERTYKEY WPD_PROPERTY_COMMON_HRESULT = new PROPERTYKEY(CAT_COMMON, 1003);

        // MTP Extensions (verified from WpdMtpExtensions.h)
        public static readonly Guid CAT_MTP_EXT = new Guid("4D545058-1A2E-4106-A357-771E0819FC56");
        public static readonly PROPERTYKEY WPD_COMMAND_MTP_EXT_GET_SUPPORTED_VENDOR_OPCODES = new PROPERTYKEY(CAT_MTP_EXT, 11);
        public static readonly PROPERTYKEY WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITHOUT_DATA_PHASE = new PROPERTYKEY(CAT_MTP_EXT, 12);
        public static readonly PROPERTYKEY WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_READ = new PROPERTYKEY(CAT_MTP_EXT, 13);
        public static readonly PROPERTYKEY WPD_COMMAND_MTP_EXT_READ_DATA = new PROPERTYKEY(CAT_MTP_EXT, 15);
        public static readonly PROPERTYKEY WPD_COMMAND_MTP_EXT_END_DATA_TRANSFER = new PROPERTYKEY(CAT_MTP_EXT, 17);

        public static readonly PROPERTYKEY WPD_PROPERTY_MTP_EXT_OPERATION_CODE = new PROPERTYKEY(CAT_MTP_EXT, 1001);
        public static readonly PROPERTYKEY WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS = new PROPERTYKEY(CAT_MTP_EXT, 1002);
        public static readonly PROPERTYKEY WPD_PROPERTY_MTP_EXT_RESPONSE_CODE = new PROPERTYKEY(CAT_MTP_EXT, 1003);
        public static readonly PROPERTYKEY WPD_PROPERTY_MTP_EXT_RESPONSE_PARAMS = new PROPERTYKEY(CAT_MTP_EXT, 1004);
        public static readonly PROPERTYKEY WPD_PROPERTY_MTP_EXT_VENDOR_OPERATION_CODES = new PROPERTYKEY(CAT_MTP_EXT, 1005);
        public static readonly PROPERTYKEY WPD_PROPERTY_MTP_EXT_TRANSFER_CONTEXT = new PROPERTYKEY(CAT_MTP_EXT, 1006);
        public static readonly PROPERTYKEY WPD_PROPERTY_MTP_EXT_TRANSFER_TOTAL_DATA_SIZE = new PROPERTYKEY(CAT_MTP_EXT, 1007);
        public static readonly PROPERTYKEY WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_TO_READ = new PROPERTYKEY(CAT_MTP_EXT, 1008);
        public static readonly PROPERTYKEY WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_READ = new PROPERTYKEY(CAT_MTP_EXT, 1009);
        public static readonly PROPERTYKEY WPD_PROPERTY_MTP_EXT_TRANSFER_DATA = new PROPERTYKEY(CAT_MTP_EXT, 1012);
        public static readonly PROPERTYKEY WPD_PROPERTY_MTP_EXT_OPTIMAL_TRANSFER_BUFFER_SIZE = new PROPERTYKEY(CAT_MTP_EXT, 1013);

        // Object & client properties
        private static readonly Guid CAT_OBJECT = new Guid("EF6B490D-5CD8-437A-AFFC-DA8B60EE4A3C");
        public static readonly PROPERTYKEY WPD_OBJECT_NAME = new PROPERTYKEY(CAT_OBJECT, 4);
        public static readonly PROPERTYKEY WPD_OBJECT_CONTENT_TYPE = new PROPERTYKEY(CAT_OBJECT, 7);
        public static readonly PROPERTYKEY WPD_OBJECT_SIZE = new PROPERTYKEY(CAT_OBJECT, 11);
        public static readonly PROPERTYKEY WPD_OBJECT_ORIGINAL_FILE_NAME = new PROPERTYKEY(CAT_OBJECT, 12);
        public static readonly PROPERTYKEY WPD_FUNCTIONAL_OBJECT_CATEGORY = new PROPERTYKEY(new Guid("8F052D93-ABCA-4FC5-A5AC-B01DF4DBE598"), 2);
        public static readonly PROPERTYKEY WPD_RESOURCE_DEFAULT = new PROPERTYKEY(new Guid("E81E79BE-34F0-41BF-B53F-F1A06AE87842"), 0);

        private static readonly Guid CAT_CLIENT = new Guid("204D9F0C-2292-4080-9F42-40664E70F859");
        public static readonly PROPERTYKEY WPD_CLIENT_NAME = new PROPERTYKEY(CAT_CLIENT, 2);
        public static readonly PROPERTYKEY WPD_CLIENT_MAJOR_VERSION = new PROPERTYKEY(CAT_CLIENT, 3);
        public static readonly PROPERTYKEY WPD_CLIENT_MINOR_VERSION = new PROPERTYKEY(CAT_CLIENT, 4);
        public static readonly PROPERTYKEY WPD_CLIENT_REVISION = new PROPERTYKEY(CAT_CLIENT, 5);
        public static readonly PROPERTYKEY WPD_CLIENT_SECURITY_QUALITY_OF_SERVICE = new PROPERTYKEY(CAT_CLIENT, 8);
    }

    [ComImport, Guid("a1567595-4c2f-4574-a6fa-ecef917b9a40"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface IPortableDeviceManager
    {
        [PreserveSig] int GetDevices(IntPtr pPnPDeviceIDs, ref uint pcPnPDeviceIDs);
        [PreserveSig] int RefreshDeviceList();
        [PreserveSig] int GetDeviceFriendlyName([MarshalAs(UnmanagedType.LPWStr)] string pszPnPDeviceID, IntPtr pDeviceFriendlyName, ref uint pcchDeviceFriendlyName);
        [PreserveSig] int GetDeviceDescription([MarshalAs(UnmanagedType.LPWStr)] string pszPnPDeviceID, IntPtr pDeviceDescription, ref uint pcchDeviceDescription);
        [PreserveSig] int GetDeviceManufacturer([MarshalAs(UnmanagedType.LPWStr)] string pszPnPDeviceID, IntPtr pDeviceManufacturer, ref uint pcchDeviceManufacturer);
        [PreserveSig] int GetDeviceProperty([MarshalAs(UnmanagedType.LPWStr)] string pszPnPDeviceID, [MarshalAs(UnmanagedType.LPWStr)] string pszDevicePropertyName, IntPtr pData, ref uint pcbData, ref uint pdwType);
        [PreserveSig] int GetPrivateDevices(IntPtr pPnPDeviceIDs, ref uint pcPnPDeviceIDs);
    }

    [ComImport, Guid("625e2df8-6392-4cf0-9ad1-3cfa5f17775c"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface IPortableDevice
    {
        [PreserveSig] int Open([MarshalAs(UnmanagedType.LPWStr)] string pszPnPDeviceID, IPortableDeviceValues pClientInfo);
        [PreserveSig] int SendCommand(uint dwFlags, IPortableDeviceValues pParameters, out IPortableDeviceValues ppResults);
        [PreserveSig] int Content(out IPortableDeviceContent ppContent);
        [PreserveSig] int Capabilities(out IntPtr ppCapabilities);
        [PreserveSig] int Cancel();
        [PreserveSig] int Close();
        [PreserveSig] int Advise(uint dwFlags, IntPtr pCallback, IPortableDeviceValues pParameters, out IntPtr ppszCookie);
        [PreserveSig] int Unadvise([MarshalAs(UnmanagedType.LPWStr)] string pszCookie);
        [PreserveSig] int GetPnPDeviceID(out IntPtr ppszPnPDeviceID);
    }

    [ComImport, Guid("6848f6f2-3155-4f86-b6f5-263eeeab3143"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface IPortableDeviceValues
    {
        [PreserveSig] int GetCount(out uint pcelt);
        [PreserveSig] int GetAt(uint index, ref PROPERTYKEY pKey, out PROPVARIANT pValue);
        [PreserveSig] int SetValue(ref PROPERTYKEY key, ref PROPVARIANT pValue);
        [PreserveSig] int GetValue(ref PROPERTYKEY key, out PROPVARIANT pValue);
        [PreserveSig] int SetStringValue(ref PROPERTYKEY key, [MarshalAs(UnmanagedType.LPWStr)] string Value);
        [PreserveSig] int GetStringValue(ref PROPERTYKEY key, [MarshalAs(UnmanagedType.LPWStr)] out string pValue);
        [PreserveSig] int SetUnsignedIntegerValue(ref PROPERTYKEY key, uint Value);
        [PreserveSig] int GetUnsignedIntegerValue(ref PROPERTYKEY key, out uint pValue);
        [PreserveSig] int SetSignedIntegerValue(ref PROPERTYKEY key, int Value);
        [PreserveSig] int GetSignedIntegerValue(ref PROPERTYKEY key, out int pValue);
        [PreserveSig] int SetUnsignedLargeIntegerValue(ref PROPERTYKEY key, ulong Value);
        [PreserveSig] int GetUnsignedLargeIntegerValue(ref PROPERTYKEY key, out ulong pValue);
        [PreserveSig] int SetSignedLargeIntegerValue(ref PROPERTYKEY key, long Value);
        [PreserveSig] int GetSignedLargeIntegerValue(ref PROPERTYKEY key, out long pValue);
        [PreserveSig] int SetFloatValue(ref PROPERTYKEY key, float Value);
        [PreserveSig] int GetFloatValue(ref PROPERTYKEY key, out float pValue);
        [PreserveSig] int SetErrorValue(ref PROPERTYKEY key, int Value);
        [PreserveSig] int GetErrorValue(ref PROPERTYKEY key, out int pValue);
        [PreserveSig] int SetKeyValue(ref PROPERTYKEY key, ref PROPERTYKEY Value);
        [PreserveSig] int GetKeyValue(ref PROPERTYKEY key, out PROPERTYKEY pValue);
        [PreserveSig] int SetBoolValue(ref PROPERTYKEY key, [MarshalAs(UnmanagedType.Bool)] bool Value);
        [PreserveSig] int GetBoolValue(ref PROPERTYKEY key, [MarshalAs(UnmanagedType.Bool)] out bool pValue);
        [PreserveSig] int SetIUnknownValue(ref PROPERTYKEY key, [MarshalAs(UnmanagedType.IUnknown)] object pValue);
        [PreserveSig] int GetIUnknownValue(ref PROPERTYKEY key, [MarshalAs(UnmanagedType.IUnknown)] out object ppValue);
        [PreserveSig] int SetGuidValue(ref PROPERTYKEY key, ref Guid Value);
        [PreserveSig] int GetGuidValue(ref PROPERTYKEY key, out Guid pValue);
        [PreserveSig] int SetBufferValue(ref PROPERTYKEY key, [In, MarshalAs(UnmanagedType.LPArray, SizeParamIndex = 2)] byte[] pValue, uint cbValue);
        [PreserveSig] int GetBufferValue(ref PROPERTYKEY key, out IntPtr ppValue, out uint pcbValue);
        [PreserveSig] int SetIPortableDeviceValuesValue(ref PROPERTYKEY key, IPortableDeviceValues pValue);
        [PreserveSig] int GetIPortableDeviceValuesValue(ref PROPERTYKEY key, out IPortableDeviceValues ppValue);
        [PreserveSig] int SetIPortableDevicePropVariantCollectionValue(ref PROPERTYKEY key, IPortableDevicePropVariantCollection pValue);
        [PreserveSig] int GetIPortableDevicePropVariantCollectionValue(ref PROPERTYKEY key, out IPortableDevicePropVariantCollection ppValue);
        [PreserveSig] int SetIPortableDeviceKeyCollectionValue(ref PROPERTYKEY key, IPortableDeviceKeyCollection pValue);
        [PreserveSig] int GetIPortableDeviceKeyCollectionValue(ref PROPERTYKEY key, out IPortableDeviceKeyCollection ppValue);
        [PreserveSig] int SetIPortableDeviceValuesCollectionValue(ref PROPERTYKEY key, IntPtr pValue);
        [PreserveSig] int GetIPortableDeviceValuesCollectionValue(ref PROPERTYKEY key, out IntPtr ppValue);
        [PreserveSig] int RemoveValue(ref PROPERTYKEY key);
        [PreserveSig] int CopyValuesFromPropertyStore(IntPtr pStore);
        [PreserveSig] int CopyValuesToPropertyStore(IntPtr pStore);
        [PreserveSig] int Clear();
    }

    [ComImport, Guid("dada2357-e0ad-492e-98db-dd61c53ba353"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface IPortableDeviceKeyCollection
    {
        [PreserveSig] int GetCount(out uint pcElems);
        [PreserveSig] int GetAt(uint dwIndex, out PROPERTYKEY pKey);
        [PreserveSig] int Add(ref PROPERTYKEY Key);
        [PreserveSig] int Clear();
        [PreserveSig] int RemoveAt(uint dwIndex);
    }

    [ComImport, Guid("89b2e422-4f1b-4316-bcef-a44afea83eb3"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface IPortableDevicePropVariantCollection
    {
        [PreserveSig] int GetCount(out uint pcElems);
        [PreserveSig] int GetAt(uint dwIndex, out PROPVARIANT pValue);
        [PreserveSig] int Add(ref PROPVARIANT pValue);
        [PreserveSig] int GetType(out ushort pvt);
        [PreserveSig] int ChangeType(ushort vt);
        [PreserveSig] int Clear();
        [PreserveSig] int RemoveAt(uint dwIndex);
    }

    [ComImport, Guid("6a96ed84-7c73-4480-9938-bf5af477d426"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface IPortableDeviceContent
    {
        [PreserveSig] int EnumObjects(uint dwFlags, [MarshalAs(UnmanagedType.LPWStr)] string pszParentObjectID, IPortableDeviceValues pFilter, out IEnumPortableDeviceObjectIDs ppEnum);
        [PreserveSig] int Properties(out IPortableDeviceProperties ppProperties);
        [PreserveSig] int Transfer(out IPortableDeviceResources ppResources);
        [PreserveSig] int CreateObjectWithPropertiesOnly(IPortableDeviceValues pValues, IntPtr ppszObjectID);
        [PreserveSig] int CreateObjectWithPropertiesAndData(IPortableDeviceValues pValues, out IStream ppData, ref uint pdwOptimalWriteBufferSize, IntPtr ppszCookie);
        [PreserveSig] int Delete(uint dwOptions, IPortableDevicePropVariantCollection pObjectIDs, out IPortableDevicePropVariantCollection ppResults);
        [PreserveSig] int GetObjectIDsFromPersistentUniqueIDs(IPortableDevicePropVariantCollection pPersistentUniqueIDs, out IPortableDevicePropVariantCollection ppObjectIDs);
        [PreserveSig] int Cancel();
        [PreserveSig] int Move(IPortableDevicePropVariantCollection pObjectIDs, [MarshalAs(UnmanagedType.LPWStr)] string pszDestinationFolderObjectID, out IPortableDevicePropVariantCollection ppResults);
        [PreserveSig] int Copy(IPortableDevicePropVariantCollection pObjectIDs, [MarshalAs(UnmanagedType.LPWStr)] string pszDestinationFolderObjectID, out IPortableDevicePropVariantCollection ppResults);
    }

    [ComImport, Guid("10ece955-cf41-4728-bfa0-41eedf1bbf19"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface IEnumPortableDeviceObjectIDs
    {
        [PreserveSig] int Next(uint cObjects, IntPtr pObjIDs, out uint pcFetched);
        [PreserveSig] int Skip(uint cObjects);
        [PreserveSig] int Reset();
        [PreserveSig] int Clone(out IEnumPortableDeviceObjectIDs ppEnum);
        [PreserveSig] int Cancel();
    }

    [ComImport, Guid("7f6d695c-03df-4439-a809-59266beee3a6"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface IPortableDeviceProperties
    {
        [PreserveSig] int GetSupportedProperties([MarshalAs(UnmanagedType.LPWStr)] string pszObjectID, out IPortableDeviceKeyCollection ppKeys);
        [PreserveSig] int GetPropertyAttributes([MarshalAs(UnmanagedType.LPWStr)] string pszObjectID, ref PROPERTYKEY key, out IPortableDeviceValues ppAttributes);
        [PreserveSig] int GetValues([MarshalAs(UnmanagedType.LPWStr)] string pszObjectID, IPortableDeviceKeyCollection pKeys, out IPortableDeviceValues ppValues);
        [PreserveSig] int SetValues([MarshalAs(UnmanagedType.LPWStr)] string pszObjectID, IPortableDeviceValues pValues, out IPortableDeviceValues ppResults);
        [PreserveSig] int Delete([MarshalAs(UnmanagedType.LPWStr)] string pszObjectID, IPortableDeviceKeyCollection pKeys);
        [PreserveSig] int Cancel();
    }

    [ComImport, Guid("fd8878ac-d841-4d17-891c-e6829cdb6934"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface IPortableDeviceResources
    {
        [PreserveSig] int GetSupportedResources([MarshalAs(UnmanagedType.LPWStr)] string pszObjectID, out IPortableDeviceKeyCollection ppKeys);
        [PreserveSig] int GetResourceAttributes([MarshalAs(UnmanagedType.LPWStr)] string pszObjectID, ref PROPERTYKEY key, out IPortableDeviceValues ppAttributes);
        [PreserveSig] int GetStream([MarshalAs(UnmanagedType.LPWStr)] string pszObjectID, ref PROPERTYKEY key, uint dwMode, ref uint pdwOptimalBufferSize, out IStream ppStream);
        [PreserveSig] int Delete([MarshalAs(UnmanagedType.LPWStr)] string pszObjectID, IPortableDeviceKeyCollection pKeys);
        [PreserveSig] int Cancel();
        [PreserveSig] int CreateResource(IPortableDeviceValues pResourceAttributes, out IStream ppData, ref uint pdwOptimalWriteBufferSize, out IntPtr ppszCookie);
    }

    public sealed class WpdDeviceInfo
    {
        public string Id;
        public string Name;
        public string Description;
        public string Manufacturer;
    }

    public sealed class WpdObjInfo
    {
        public string Id;
        public string Name;
        public ulong Size;
        public bool IsFolder;
        public bool IsStorage;
    }

    public sealed class WpdSession : IDisposable
    {
        public IPortableDevice Device;
        public IPortableDeviceContent Content;
        public IPortableDeviceProperties Props;
        public IPortableDeviceResources Resources;
        public WpdDeviceInfo Info;

        public static IPortableDeviceValues NewValues()
        {
            return (IPortableDeviceValues)Activator.CreateInstance(Type.GetTypeFromCLSID(WpdGuids.CLSID_PortableDeviceValues));
        }

        public static IPortableDeviceKeyCollection NewKeyCollection()
        {
            return (IPortableDeviceKeyCollection)Activator.CreateInstance(Type.GetTypeFromCLSID(WpdGuids.CLSID_PortableDeviceKeyCollection));
        }

        public static IPortableDevicePropVariantCollection NewPropVarCollection()
        {
            return (IPortableDevicePropVariantCollection)Activator.CreateInstance(Type.GetTypeFromCLSID(WpdGuids.CLSID_PortableDevicePropVariantCollection));
        }

        private static void ReleaseCom(object o)
        {
            if (o != null && Marshal.IsComObject(o))
            {
                try { Marshal.ReleaseComObject(o); } catch { }
            }
        }

        public static List<WpdDeviceInfo> EnumerateDevices()
        {
            var list = new List<WpdDeviceInfo>();
            var mgr = (IPortableDeviceManager)Activator.CreateInstance(Type.GetTypeFromCLSID(WpdGuids.CLSID_PortableDeviceManager));
            try
            {
                mgr.RefreshDeviceList();
                uint count = 0;
                int hr = mgr.GetDevices(IntPtr.Zero, ref count);
                if (hr < 0 || count == 0) return list;

                IntPtr buf = Marshal.AllocCoTaskMem((int)count * IntPtr.Size);
                try
                {
                    for (int i = 0; i < (int)count; i++) Marshal.WriteIntPtr(buf, i * IntPtr.Size, IntPtr.Zero);
                    hr = mgr.GetDevices(buf, ref count);
                    if (hr < 0) return list;

                    for (uint i = 0; i < count; i++)
                    {
                        IntPtr pId = Marshal.ReadIntPtr(buf, (int)i * IntPtr.Size);
                        if (pId == IntPtr.Zero) continue;
                        string id = Marshal.PtrToStringUni(pId);
                        Marshal.FreeCoTaskMem(pId);
                        var di = new WpdDeviceInfo { Id = id };
                        di.Name = GetFriendlyName(mgr, id);
                        di.Description = GetDescription(mgr, id);
                        di.Manufacturer = GetManufacturer(mgr, id);
                        list.Add(di);
                    }
                }
                finally
                {
                    Marshal.FreeCoTaskMem(buf);
                }
            }
            finally
            {
                ReleaseCom(mgr);
            }
            return list;
        }

        private static string GetFriendlyName(IPortableDeviceManager mgr, string id)
        {
            uint len = 0;
            if (mgr.GetDeviceFriendlyName(id, IntPtr.Zero, ref len) < 0 || len == 0) return "";
            IntPtr p = Marshal.AllocCoTaskMem((int)(len + 2) * 2);
            try { return mgr.GetDeviceFriendlyName(id, p, ref len) >= 0 ? (Marshal.PtrToStringUni(p) ?? "") : ""; }
            finally { Marshal.FreeCoTaskMem(p); }
        }

        private static string GetDescription(IPortableDeviceManager mgr, string id)
        {
            uint len = 0;
            if (mgr.GetDeviceDescription(id, IntPtr.Zero, ref len) < 0 || len == 0) return "";
            IntPtr p = Marshal.AllocCoTaskMem((int)(len + 2) * 2);
            try { return mgr.GetDeviceDescription(id, p, ref len) >= 0 ? (Marshal.PtrToStringUni(p) ?? "") : ""; }
            finally { Marshal.FreeCoTaskMem(p); }
        }

        private static string GetManufacturer(IPortableDeviceManager mgr, string id)
        {
            uint len = 0;
            if (mgr.GetDeviceManufacturer(id, IntPtr.Zero, ref len) < 0 || len == 0) return "";
            IntPtr p = Marshal.AllocCoTaskMem((int)(len + 2) * 2);
            try { return mgr.GetDeviceManufacturer(id, p, ref len) >= 0 ? (Marshal.PtrToStringUni(p) ?? "") : ""; }
            finally { Marshal.FreeCoTaskMem(p); }
        }

        public static WpdSession Open(WpdDeviceInfo info)
        {
            var dev = (IPortableDevice)Activator.CreateInstance(Type.GetTypeFromCLSID(WpdGuids.CLSID_PortableDevice));
            var client = NewValues();
            var k = WpdGuids.WPD_CLIENT_NAME; client.SetStringValue(ref k, "NandMtpPull");
            k = WpdGuids.WPD_CLIENT_MAJOR_VERSION; client.SetUnsignedIntegerValue(ref k, 1);
            k = WpdGuids.WPD_CLIENT_MINOR_VERSION; client.SetUnsignedIntegerValue(ref k, 0);
            k = WpdGuids.WPD_CLIENT_REVISION; client.SetUnsignedIntegerValue(ref k, 0);
            k = WpdGuids.WPD_CLIENT_SECURITY_QUALITY_OF_SERVICE; client.SetUnsignedIntegerValue(ref k, 0x00020000); // SECURITY_IMPERSONATION

            int hr;
            try
            {
                hr = dev.Open(info.Id, client);
            }
            finally
            {
                ReleaseCom(client);
            }
            if (hr < 0) { ReleaseCom(dev); Marshal.ThrowExceptionForHR(hr); }

            var s = new WpdSession { Device = dev, Info = info };
            hr = dev.Content(out s.Content);
            if (hr < 0) Marshal.ThrowExceptionForHR(hr);
            hr = s.Content.Properties(out s.Props);
            if (hr < 0) Marshal.ThrowExceptionForHR(hr);
            hr = s.Content.Transfer(out s.Resources);
            if (hr < 0) Marshal.ThrowExceptionForHR(hr);
            return s;
        }

        public byte[] MtpReadCommand(ushort opCode, uint[] parameters, out ushort respCode)
        {
            respCode = 0;
            IPortableDeviceValues cmd = null;
            IPortableDevicePropVariantCollection pcoll = null;
            IPortableDeviceValues res = null;
            string ctx = null;
            ulong total = 0;
            uint optimal = 256 * 1024;
            var cat = WpdGuids.WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_READ.fmtid;
            PROPERTYKEY k;
            int cmdHr = 0;

            try
            {
                cmd = NewValues();
                k = WpdGuids.WPD_PROPERTY_COMMON_COMMAND_CATEGORY;
                cmd.SetGuidValue(ref k, ref cat);
                k = WpdGuids.WPD_PROPERTY_COMMON_COMMAND_ID;
                cmd.SetUnsignedIntegerValue(ref k, WpdGuids.WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_READ.pid);
                k = WpdGuids.WPD_PROPERTY_MTP_EXT_OPERATION_CODE;
                cmd.SetUnsignedIntegerValue(ref k, opCode);

                pcoll = NewPropVarCollection();
                if (parameters != null)
                {
                    foreach (var p in parameters)
                    {
                        var pv = PROPVARIANT.FromUInt32(p);
                        pcoll.Add(ref pv);
                    }
                }
                k = WpdGuids.WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS;
                cmd.SetIPortableDevicePropVariantCollectionValue(ref k, pcoll);

                int hr = Device.SendCommand(0, cmd, out res);
                if (hr < 0) throw new COMException("SendCommand EXECUTE failed for 0x" + opCode.ToString("X4"), hr);
                k = WpdGuids.WPD_PROPERTY_COMMON_HRESULT;
                res.GetErrorValue(ref k, out cmdHr);
                if (cmdHr < 0) throw new COMException("MTP EXECUTE HRESULT failed for 0x" + opCode.ToString("X4"), cmdHr);

                k = WpdGuids.WPD_PROPERTY_MTP_EXT_TRANSFER_CONTEXT;
                hr = res.GetStringValue(ref k, out ctx);
                if (hr < 0) throw new COMException("Missing MTP transfer context", hr);

                k = WpdGuids.WPD_PROPERTY_MTP_EXT_TRANSFER_TOTAL_DATA_SIZE;
                res.GetUnsignedLargeIntegerValue(ref k, out total);

                k = WpdGuids.WPD_PROPERTY_MTP_EXT_OPTIMAL_TRANSFER_BUFFER_SIZE;
                uint opt = 0;
                if (res.GetUnsignedIntegerValue(ref k, out opt) >= 0 && opt > 0) optimal = opt;
                if (optimal < 16 * 1024) optimal = 16 * 1024;
                if (optimal > 1024 * 1024) optimal = 1024 * 1024;
            }
            finally
            {
                if (cmd != null) { try { cmd.Clear(); } catch { } ReleaseCom(cmd); }
                ReleaseCom(pcoll);
                if (res != null) { try { res.Clear(); } catch { } ReleaseCom(res); }
            }

            using (var ms = new System.IO.MemoryStream(total > 0 && total < int.MaxValue ? (int)total : 65536))
            {
                byte[] scratch = new byte[optimal];
                try
                {
                    while (true)
                    {
                        uint ask = optimal;
                        if (total > 0)
                        {
                            ulong rem = total - (ulong)ms.Length;
                            if (rem == 0) break;
                            if (rem < ask) ask = (uint)rem;
                        }
                        IPortableDeviceValues rcmd = null;
                        IPortableDeviceValues rres = null;
                        try
                        {
                            rcmd = NewValues();
                            k = WpdGuids.WPD_PROPERTY_COMMON_COMMAND_CATEGORY;
                            rcmd.SetGuidValue(ref k, ref cat);
                            k = WpdGuids.WPD_PROPERTY_COMMON_COMMAND_ID;
                            rcmd.SetUnsignedIntegerValue(ref k, WpdGuids.WPD_COMMAND_MTP_EXT_READ_DATA.pid);
                            k = WpdGuids.WPD_PROPERTY_MTP_EXT_TRANSFER_CONTEXT;
                            rcmd.SetStringValue(ref k, ctx);
                            k = WpdGuids.WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_TO_READ;
                            rcmd.SetUnsignedIntegerValue(ref k, ask);
                            k = WpdGuids.WPD_PROPERTY_MTP_EXT_TRANSFER_DATA;
                            rcmd.SetBufferValue(ref k, scratch, ask);

                            int hr = Device.SendCommand(0, rcmd, out rres);
                            if (hr < 0)
                                throw new COMException(string.Format("SendCommand READ_DATA failed HR=0x{0:X8} op=0x{1:X4} total={2} read={3} ask={4} opt={5}", (uint)hr, opCode, total, ms.Length, ask, optimal), hr);
                            k = WpdGuids.WPD_PROPERTY_COMMON_HRESULT;
                            rres.GetErrorValue(ref k, out cmdHr);
                            if (cmdHr < 0)
                                throw new COMException(string.Format("MTP READ_DATA HRESULT=0x{0:X8} op=0x{1:X4} total={2} read={3} ask={4} opt={5}", (uint)cmdHr, opCode, total, ms.Length, ask, optimal), cmdHr);

                            uint got = 0;
                            k = WpdGuids.WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_READ;
                            rres.GetUnsignedIntegerValue(ref k, out got);
                            if (got == 0) break;

                            IntPtr bufPtr = IntPtr.Zero;
                            uint bufLen = 0;
                            k = WpdGuids.WPD_PROPERTY_MTP_EXT_TRANSFER_DATA;
                            hr = rres.GetBufferValue(ref k, out bufPtr, out bufLen);
                            if (hr < 0 || bufPtr == IntPtr.Zero)
                                throw new COMException(string.Format("READ_DATA missing buffer HR=0x{0:X8} op=0x{1:X4} got={2}", (uint)hr, opCode, got), hr);
                            try
                            {
                                uint take = Math.Min(got, bufLen);
                                if (scratch.Length < take) scratch = new byte[take];
                                Marshal.Copy(bufPtr, scratch, 0, (int)take);
                                ms.Write(scratch, 0, (int)take);
                            }
                            finally
                            {
                                Marshal.FreeCoTaskMem(bufPtr);
                            }
                            if (total == 0 && got < ask) break;
                        }
                        finally
                        {
                            if (rcmd != null) { try { rcmd.Clear(); } catch { } ReleaseCom(rcmd); }
                            if (rres != null) { try { rres.Clear(); } catch { } ReleaseCom(rres); }
                        }
                    }
                }
                finally
                {
                    IPortableDeviceValues ecmd = null;
                    IPortableDeviceValues eres = null;
                    try
                    {
                        ecmd = NewValues();
                        k = WpdGuids.WPD_PROPERTY_COMMON_COMMAND_CATEGORY;
                        ecmd.SetGuidValue(ref k, ref cat);
                        k = WpdGuids.WPD_PROPERTY_COMMON_COMMAND_ID;
                        ecmd.SetUnsignedIntegerValue(ref k, WpdGuids.WPD_COMMAND_MTP_EXT_END_DATA_TRANSFER.pid);
                        k = WpdGuids.WPD_PROPERTY_MTP_EXT_TRANSFER_CONTEXT;
                        ecmd.SetStringValue(ref k, ctx);
                        if (Device.SendCommand(0, ecmd, out eres) >= 0 && eres != null)
                        {
                            uint rc = 0;
                            k = WpdGuids.WPD_PROPERTY_MTP_EXT_RESPONSE_CODE;
                            if (eres.GetUnsignedIntegerValue(ref k, out rc) >= 0) respCode = (ushort)rc;
                        }
                    }
                    finally
                    {
                        if (ecmd != null) { try { ecmd.Clear(); } catch { } ReleaseCom(ecmd); }
                        if (eres != null) { try { eres.Clear(); } catch { } ReleaseCom(eres); }
                    }
                }
                return ms.ToArray();
            }
        }

        public List<WpdObjInfo> ListChildren(string parentId)
        {
            var result = new List<WpdObjInfo>();
            IEnumPortableDeviceObjectIDs en;
            int hr = Content.EnumObjects(0, parentId, null, out en);
            if (hr < 0) throw new COMException("EnumObjects failed for " + parentId + " HR=0x" + ((uint)hr).ToString("X8"), hr);
            if (en == null) return result;

            var keys = NewKeyCollection();
            var k = WpdGuids.WPD_OBJECT_NAME; keys.Add(ref k);
            k = WpdGuids.WPD_OBJECT_ORIGINAL_FILE_NAME; keys.Add(ref k);
            k = WpdGuids.WPD_OBJECT_SIZE; keys.Add(ref k);
            k = WpdGuids.WPD_OBJECT_CONTENT_TYPE; keys.Add(ref k);
            k = WpdGuids.WPD_FUNCTIONAL_OBJECT_CATEGORY; keys.Add(ref k);

            const int batchSize = 32;
            IntPtr idsBuf = Marshal.AllocCoTaskMem(batchSize * IntPtr.Size);
            try
            {
                while (true)
                {
                    for (int i = 0; i < batchSize; i++) Marshal.WriteIntPtr(idsBuf, i * IntPtr.Size, IntPtr.Zero);
                    uint fetched = 0;
                    hr = en.Next((uint)batchSize, idsBuf, out fetched);
                    if (hr < 0 || fetched == 0) break;
                    for (uint i = 0; i < fetched; i++)
                    {
                        IntPtr pOid = Marshal.ReadIntPtr(idsBuf, (int)i * IntPtr.Size);
                        if (pOid == IntPtr.Zero) continue;
                        string oid = Marshal.PtrToStringUni(pOid);
                        Marshal.FreeCoTaskMem(pOid);
                        var obj = new WpdObjInfo { Id = oid };
                        IPortableDeviceValues pv = null;
                        try
                        {
                            if (Props.GetValues(oid, keys, out pv) >= 0 && pv != null)
                            {
                                string s;
                                k = WpdGuids.WPD_OBJECT_ORIGINAL_FILE_NAME;
                                if (pv.GetStringValue(ref k, out s) == 0 && !string.IsNullOrEmpty(s)) obj.Name = s;
                                if (string.IsNullOrEmpty(obj.Name))
                                {
                                    k = WpdGuids.WPD_OBJECT_NAME;
                                    if (pv.GetStringValue(ref k, out s) == 0) obj.Name = s;
                                }
                                k = WpdGuids.WPD_OBJECT_SIZE;
                                pv.GetUnsignedLargeIntegerValue(ref k, out obj.Size);
                                Guid ct;
                                k = WpdGuids.WPD_OBJECT_CONTENT_TYPE;
                                if (pv.GetGuidValue(ref k, out ct) == 0)
                                {
                                    obj.IsFolder = (ct == WpdGuids.WPD_CONTENT_TYPE_FOLDER);
                                    if (ct == WpdGuids.WPD_CONTENT_TYPE_FUNCTIONAL_OBJECT)
                                    {
                                        Guid fc;
                                        k = WpdGuids.WPD_FUNCTIONAL_OBJECT_CATEGORY;
                                        if (pv.GetGuidValue(ref k, out fc) == 0 && fc == WpdGuids.WPD_FUNCTIONAL_CATEGORY_STORAGE)
                                        {
                                            obj.IsStorage = true;
                                            obj.IsFolder = true;
                                        }
                                    }
                                }
                            }
                        }
                        finally
                        {
                            ReleaseCom(pv);
                        }
                        if (obj.Name == null) obj.Name = "";
                        result.Add(obj);
                    }
                    if (hr != 0) break;
                }
            }
            finally
            {
                Marshal.FreeCoTaskMem(idsBuf);
                ReleaseCom(keys);
                ReleaseCom(en);
            }
            return result;
        }

        public IStream OpenReadStream(string objectId, out uint optimalBuf)
        {
            optimalBuf = 1024 * 1024;
            var k = WpdGuids.WPD_RESOURCE_DEFAULT;
            IStream st;
            int hr = Resources.GetStream(objectId, ref k, 0 /* STGM_READ */, ref optimalBuf, out st);
            if (hr < 0) Marshal.ThrowExceptionForHR(hr);
            return st;
        }

        public void Dispose()
        {
            try { if (Device != null) Device.Close(); } catch { }
            ReleaseCom(Resources);
            ReleaseCom(Props);
            ReleaseCom(Content);
            ReleaseCom(Device);
            Device = null;
            Content = null;
            Props = null;
            Resources = null;
        }
    }
}

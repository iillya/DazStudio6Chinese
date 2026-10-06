"""Expand reviewed plugin label families into exact, observed dictionary keys."""
import re


def plugin_terms(sources):
    pairs = {}

    def add(source, target):
        if source in sources:
            pairs[source] = target

    for axis in 'XYZ':
        for base, zh in {'Dome Orientation':'穹顶朝向', 'Dome Origin':'穹顶原点',
                         'Ground Origin':'地面原点', 'Bias':'偏置'}.items():
            add(f'{base} {axis}', f'{zh} {axis}')
        for action, zh in {'Rotate':'旋转', 'Scale':'缩放', 'Translate':'平移'}.items():
            add(f'{axis} Projection {action}', f'{axis} 投影{zh}')
        for kind, zh in {'Dynamic':'动态', 'Static':'静态'}.items():
            add(f'Rotate {kind} Sphere on the {axis} axis', f'绕 {axis} 轴旋转{zh}球体')
    for axes in ['XYZ','XZY','YXZ','YZX','ZXY','ZYX']:
        add('Rotation Order ' + axes, '旋转顺序 ' + axes)
    for axis in 'UVW':
        add(axis + ' Maximum', axis + ' 最大值')
        add(axis + ' Minimum', axis + ' 最小值')
    for index in range(1, 6):
        add(f'Lens Distortion K{index}', f'镜头畸变 K{index}')
    for index in (1, 2):
        for field, zh in {'Bias':'偏置','Density':'密度','Seed':'随机种子','Strength':'强度'}.items():
            for tail, suffix in {'':'',' Texture':'贴图'}.items():
                add(f'Clump Clumping{index} {field}{tail}', f'聚束 {index} {zh}{suffix}')
        for field, zh in {'Apply':'应用阶段','Freq Depth':'频率深度','Freq Mult':'频率倍数',
                          'Freq Ratio':'频率比例','Frequency':'频率','Strength':'强度'}.items():
            for tail, suffix in {'':'',' Texture':'贴图'}.items():
                add(f'Tweak Scraggle{index} {field}{tail}', f'微调散乱 {index} {zh}{suffix}')
    groups = {
        'Distribute': ('分布', {'Color Base':'根部颜色','Color Tip':'末端颜色','Density':'密度',
            'Peppering Amount':'黑发混入量','Peppering Max':'黑发混入最大值','Peppering Min':'黑发混入最小值',
            'Root Darkening Amount':'根部加深量','Root Darkening Bias':'根部加深偏置',
            'Salting Amount':'白发混入量','Salting Max':'白发混入最大值','Salting Min':'白发混入最小值',
            'Seed':'随机种子','Width Base':'根部宽度','Width Tip':'末端宽度'}),
        'Style': ('造型', {'Auto Parting':'自动分缝','Auto Parting Threshold':'自动分缝阈值',
            'Comb Curves':'梳理曲线','Curl Curves':'卷曲曲线','Cut Curves':'剪切曲线',
            'Extend Curves':'延长曲线','Interpolation Mode':'插值模式','Interpolation Seg Length':'插值段长',
            'Reset Curves':'重置曲线','Scale Curves':'缩放曲线','Select Curve Points':'选择曲线点',
            'Select Curves':'选择曲线','Select Curves by Base':'按根部选择曲线',
            'Select Curves by Tip':'按末端选择曲线','Single Guide Base':'单引导线根部',
            'Single Guide Bias':'单引导线偏置','Single Guide':'单引导线','Single Guide Tip':'单引导线末端',
            'Surface Attract Curves':'表面吸引曲线'}),
        'Tweak': ('微调', {'Frizz Base':'根部毛躁','Frizz Seed':'毛躁种子','Frizz Tip':'末端毛躁',
            'Random Length':'随机长度','Random Length Seed':'随机长度种子',
            'Random Root Angle Pitch':'随机根部俯仰角','Random Root Angle Roll':'随机根部翻滚角',
            'Random Root Angle Seed':'随机根部角度种子','Random Root Angle Yaw':'随机根部偏航角',
            'Reduce Length':'缩短长度'})
    }
    for prefix, (group, fields) in groups.items():
        for field, zh in fields.items():
            for tail, suffix in {'':'',' Texture':'贴图'}.items():
                add(f'{prefix} {field}{tail}', f'{group}：{zh}{suffix}')
    for component in ['R', 'TT', 'TRT']:
        for field, zh in {'Colour':'颜色','Colour Blend':'颜色混合','Intensity':'强度',
                          'Longitudinal Shift':'纵向偏移','Longitudinal Width':'纵向宽度'}.items():
            add(component + ' ' + field, component + ' ' + zh)
    for source in sources:
        # Shader type identifiers retain their spelling and dimensions.
        match = re.fullmatch(r'Choose ((?:Bool|Int|Float|Double)(?:[234](?:x[234])?)?|Color|String|Material)', source)
        if match:
            label = {'Color':'颜色','String':'字符串','Material':'材质'}.get(match[1], match[1])
            add(source, '选择 ' + label)
        match = re.fullmatch(r'((?:Bool|Int|Float|Double)[234](?:x[234])?) At', source)
        if match:
            add(source, match[1] + ' 按索引取值')
    # Finite command families; emit only strings observed in the host inventory.
    for axis in 'XYZ':
        add(f'Create {axis} Axis Weights', f'创建 {axis} 轴权重')
        add(f'Clear {axis} Axis Weights', f'清除 {axis} 轴权重')
        add(f'Local {axis} Map', f'局部 {axis} 轴贴图')
        add(f'{axis} Axis:', f'{axis} 轴：')
        for side, zh in {'Left':'左侧', 'Right':'右侧'}.items():
            add(f'Create {side} {axis} Bulge Weights', f'创建 {axis} 轴{zh}膨胀权重')
            add(f'Clear {side} {axis} Bulge Weights', f'清除 {axis} 轴{zh}膨胀权重')
            add(f'Bulge {axis} {side} Map', f'{axis} 轴{zh}膨胀贴图')
            add(f'Activates the {axis} axis {side.lower()} bulge map for the current bone.',
                f'激活当前骨骼的 {axis} 轴{zh}膨胀贴图。')
        add(f'Activates the {axis} axis rotation map for the current bone.',
            f'激活当前骨骼的 {axis} 轴旋转贴图。')
    for field, zh in {'Compatibilities':'兼容性', 'Compatibility Base':'兼容基准',
                       'Custom Categories':'自定义类别', 'Default Categories':'默认类别',
                       'Categories':'类别', 'Description':'说明', 'Tags':'标签',
                       'User Notes':'用户备注', 'User Words':'用户关键词',
                       'UserWords':'用户关键词'}.items():
        add(f'Add {field} to Selected File(s)', f'为所选文件添加{zh}')
        add(f'Delete {field} from Selected File(s)', f'删除所选文件的{zh}')
    for kind, zh in {'Dynamic Surface':'动态表面', 'Dynamic Surface Add-On':'动态表面附加项',
                      'Hair':'毛发', 'Static Surface':'静态表面', 'Volume':'体积',
                      'Volume Add-On':'体积附加项'}.items():
        add(f'Add %1 Modifier: {kind}', f'添加 %1 修改器：{zh}')
    for action, zh in {'delete':'删除', 'remove':'移除'}.items():
        for item, label in {'files':'文件', 'references':'引用'}.items():
            add(f'Are you sure you want to {action} the %1 selected {item}?',
                f'确定要{zh}所选的 %1 个{label}吗？')
        for item, label in {'file':'文件', 'reference':'引用'}.items():
            add(f'Are you sure you want to {action} the selected {item}?',
                f'确定要{zh}所选{label}吗？')
    add('Are you sure you want to remove the %1 orphaned references?',
        '确定要移除 %1 个孤立引用吗？')
    add('Are you sure you want to remove the orphaned reference?', '确定要移除孤立引用吗？')
    for kind, zh in {'Face Group':'面组', 'Region':'区域', 'Rigid Follow Node':'刚性跟随节点',
                      'Rigidity Group':'刚性组', 'Surface':'表面'}.items():
        add(f'Creates a new {kind} from the selected faces.', f'从所选面创建新的{zh}。')
        add(f'Creates a new {kind}.', f'创建新的{zh}。')
    for edge, zh in {'bottom':'底部', 'left':'左侧', 'right':'右侧', 'top':'顶部'}.items():
        add(f'Adjusts the position of selected bricks in the current shader so that the {edge} edges are aligned.',
            f'调整当前着色器中所选节点的位置，使其{zh}边缘对齐。')
    for kind, zh in {'Constant':'常量', 'Linear':'线性', 'TCB':'TCB'}.items():
        add(f'Sets the interpolation type on the selected key(s) to the "{kind}" type.',
            f'将所选关键帧的插值类型设为“{zh}”。')
    for kind, zh in {'Node Recurse':'节点及其子级', 'Node':'节点', 'Object':'对象', 'Properties':'属性'}.items():
        add(f'Sets the key creation scope for the Timeline pane to "{kind}".',
            f'将时间线面板的关键帧创建范围设为“{zh}”。')
    for kind, zh in {'Advanced':'高级', 'Basic':'基础', 'Intermediate':'中级'}.items():
        add(f'Sets the view of the Timeline pane to "{kind}" mode.', f'将时间线面板视图设为“{zh}”模式。')
    for kind, zh in {'Alias':'别名', 'Hidden':'隐藏', 'Other':'其他', 'Rotation':'旋转',
                      'Scale':'缩放', 'Translation':'位移'}.items():
        add(f'Sets the visible property types for the Timeline pane to include "{kind}" properties.',
            f'在时间线面板中显示“{zh}”类型的属性。')
    for direction, zh in {'down':'下移', 'up':'上移'}.items():
        add(f'Moves the root node of an item in the Timeline pane dopesheet {direction} in the list.',
            f'在时间线面板摄影表的列表中{zh}项目的根节点。')
    for direction, zh in {'bottom':'底部', 'top':'顶部'}.items():
        add(f'Moves the root node of an item in the Timeline pane dopesheet to the {direction} of the list.',
            f'将时间线面板摄影表中的项目根节点移到列表{zh}。')
    for verb, zh in {'Locks':'锁定', 'Unlocks':'解锁'}.items():
        for which, label in {'all bones':'所有骨骼', 'the selected bones':'所选骨骼',
                             'the unselected bones':'未选骨骼'}.items():
            add(f'{verb} the bone bindings (weights) of {which} that belong to the primary selected figure.',
                f'{zh}主选角色中{label}的骨骼绑定（权重）。')
    # Observed form-field labels with punctuation are exact keys, not fuzzy
    # aliases. Keep the punctuation rather than adding whitespace to metrics.
    for field, zh in {
        'Action':'操作', 'Actions':'操作', 'Application':'应用程序', 'Aspect':'宽高比',
        'Background':'背景', 'Class':'类', 'Coordinates':'坐标', 'Created':'创建时间',
        'Creator':'创建者', 'Default':'默认', 'Device':'设备', 'Diameter':'直径',
        'Dimensions':'尺寸', 'Divisions':'分段数', 'Evaluation':'求值', 'Faces':'面',
        'Features':'功能', 'Filename':'文件名', 'Filter':'筛选器', 'Flip':'翻转',
        'Frames':'帧', 'Gamma':'伽马', 'Geometry':'几何体', 'Groups':'组',
        'Icon':'图标', 'Image':'图像', 'Images':'图像', 'Information':'信息',
        'Invert':'反转', 'Label':'标签', 'Language':'语言', 'Layer':'图层',
        'Layout':'布局', 'Light':'灯光', 'Line':'行', 'Lines':'行', 'Link':'链接',
        'Locked':'锁定', 'Maps':'贴图', 'Master':'主控', 'Max':'最大值', 'Min':'最小值',
        'Menus':'菜单', 'Metadata':'元数据', 'Modified':'修改时间', 'Modifier':'修改器',
        'Modifiers':'修改器', 'Modulo':'取模', 'Node':'节点', 'Nodes':'节点',
        'Note':'备注', 'Nudge':'微调', 'Object':'对象', 'Objects':'对象', 'Options':'选项',
        'Orientation':'朝向', 'Origin':'原点', 'Other':'其他', 'Owner':'所有者',
        'Path':'路径', 'Pixels':'像素', 'Pose':'姿势', 'Position':'位置', 'Product':'产品',
        'Prop':'道具', 'Properties':'属性', 'Property':'属性', 'Raw':'原始',
        'Reason':'原因', 'Regions':'区域', 'Requester':'请求者', 'Root':'根节点',
        'Rotation':'旋转', 'Scalar':'标量', 'Scales':'缩放', 'Segments':'分段',
        'Settings':'设置', 'Sides':'边数', 'Size':'大小', 'Skeleton':'骨架',
        'Snapping':'吸附', 'Source':'源', 'Strength':'强度', 'Subdivision':'细分',
        'Text':'文本', 'Time':'时间', 'Toolbars':'工具栏', 'Translate':'位移',
        'Translation':'位移', 'Triangles':'三角形', 'Vendor':'供应商', 'Vertices':'顶点',
        'View':'视图', 'Website':'网站'
    }.items():
        for suffix in (':', ' :'):
            add(field + suffix, zh + '：')
    return pairs
